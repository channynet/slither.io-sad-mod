package application

// Native adaptation of the original manager: one state owner and one WebSocket
// reader per worm. The original listeners and steering are reused, with a live
// destination instead of (32000, 32000). Cancellation closes all connections.
import (
	"context"
	"errors"
	"math"
	"net/http"
	"sync"
	"time"

	"github.com/fasthttp/websocket"
	"go.uber.org/zap"
)

type NativeTarget struct {
	sync.RWMutex
	X, Y    int
	control SwarmControl
}

func (t *NativeTarget) Set(x, y float64) bool {
	if math.IsNaN(x) || math.IsNaN(y) || math.IsInf(x, 0) || math.IsInf(y, 0) || math.Abs(x) > 1000000 || math.Abs(y) > 1000000 {
		return false
	}
	t.Lock()
	t.X = int(x)
	t.Y = int(y)
	t.Unlock()
	return true
}
func (t *NativeTarget) Point() (int, int) { t.RLock(); defer t.RUnlock(); return t.X, t.Y }

type NativeEngine struct {
	manager                *MissileManager
	proxies                []string
	total                  int
	Target                 NativeTarget
	gate                   sync.Mutex
	nextConnect            time.Time
	connectGap, retryPause time.Duration
	admissionStopped       bool
	admissionDone          chan struct{}
	// Optional diagnostic sink; callbacks run on the owning worm's goroutine.
	OnError func(index int, detail string)
}

func (e *NativeEngine) reportError(index int, err error) {
	if e.OnError != nil && err != nil {
		e.OnError(index, err.Error())
	}
}

func NewNativeEngine(properties *ProgramProperties) (*NativeEngine, error) {
	proxies, err := properties.ReadProxyList()
	if err != nil {
		return nil, errors.New("proxy_file")
	}
	total := properties.TotalBots
	if total == 0 && properties.BotsPerProxy >= 1 && properties.BotsPerProxy <= 100 && len(proxies) <= 100 {
		total = len(proxies) * properties.BotsPerProxy
	}
	if len(proxies) < 1 || total < 1 || total > 100 {
		return nil, errors.New("bot_count")
	}
	m := &MissileManager{Properties: properties, Logger: zap.NewNop(), ListenerFunctions: make(map[int]ListenerFunc)}
	m.InitializeListeners()
	return &NativeEngine{manager: m, proxies: proxies, total: total, connectGap: time.Second, retryPause: 30 * time.Second, admissionDone: make(chan struct{})}, nil
}
func (e *NativeEngine) Count() int { return e.total }
func (e *NativeEngine) waitConnect(ctx context.Context) bool {
	for ctx.Err() == nil {
		e.gate.Lock()
		if e.admissionStopped {
			e.gate.Unlock()
			return false
		}
		wait := time.Until(e.nextConnect)
		if wait <= 0 {
			e.nextConnect = time.Now().Add(e.connectGap)
			e.gate.Unlock()
			return true
		}
		e.gate.Unlock()
		timer := time.NewTimer(wait)
		select {
		case <-ctx.Done():
			timer.Stop()
			return false
		case <-e.admissionDone:
			timer.Stop()
			return false
		case <-timer.C:
		}
	}
	return false
}

// Stop new connections for this run; existing worms remain controllable.
func (e *NativeEngine) stopAdmission() {
	e.gate.Lock()
	defer e.gate.Unlock()
	if !e.admissionStopped {
		e.admissionStopped = true
		if e.admissionDone != nil {
			close(e.admissionDone)
		}
	}
}

func admissionFailure(err error) string {
	var handshake *HandshakeError
	if errors.As(err, &handshake) {
		switch handshake.StatusCode {
		case http.StatusUnauthorized, http.StatusForbidden:
			return "access_denied"
		case http.StatusTooManyRequests:
			return "rate_limited"
		}
	}
	var closed *websocket.CloseError
	if errors.As(err, &closed) {
		switch closed.Code {
		case websocket.ClosePolicyViolation:
			return "access_denied"
		case websocket.CloseTryAgainLater:
			return "rate_limited"
		}
	}
	return ""
}
func (e *NativeEngine) coolDown() {
	e.gate.Lock()
	defer e.gate.Unlock()
	until := time.Now().Add(e.retryPause)
	if until.After(e.nextConnect) {
		e.nextConnect = until
	}
}
func (e *NativeEngine) Run(ctx context.Context, report func(int, string)) {
	var workers sync.WaitGroup
	for index := 0; index < e.Count(); index++ {
		workers.Add(1)
		go func(index int) { defer workers.Done(); e.runWorm(ctx, index, report) }(index)
	}
	workers.Wait()
}
func (e *NativeEngine) runWorm(ctx context.Context, index int, report func(int, string)) {
	delay := time.Second
	for ctx.Err() == nil {
		if !e.waitConnect(ctx) {
			if ctx.Err() == nil {
				report(index, "admission_stopped")
			}
			return
		}
		worm := NewEarthworm(e.manager, e.proxies[index%len(e.proxies)])
		if e.manager.Properties.DirectOnly {
			worm.Dialer.Proxy = nil
		}
		report(index, "connecting")
		healthyDeath := false
		if err := worm.ConnectToServerContext(ctx, e.manager.Properties.ServerAddress); err != nil {
			if ctx.Err() != nil {
				return
			}
			e.reportError(index, err)
			if state := admissionFailure(err); state != "" {
				e.stopAdmission()
				report(index, state)
				return
			}
			e.coolDown()
			report(index, "connection_failed")
		} else {
			report(index, "connected")
			state := e.serve(ctx, worm, index, report)
			_ = worm.Connection.Close()
			if state == "stopped" {
				return
			}
			if state == "access_denied" || state == "rate_limited" {
				e.stopAdmission()
				report(index, state)
				return
			}
			healthyDeath = state == "respawning"
			if worm.IsInitialized && worm.Identifier != 0 {
				delay = time.Second
			}
			if state == "handshake_rejected" || state == "handshake_timeout" || state == "connection_closed" {
				e.coolDown()
			}
			report(index, state)
		}
		select {
		case <-ctx.Done():
			return
		case <-time.After(delay):
		}
		if !healthyDeath && delay < 15*time.Second {
			delay = min(delay*2, 15*time.Second)
		}
	}
}

type receivedPacket struct {
	kind int
	data []byte
	err  error
}

func (e *NativeEngine) serve(ctx context.Context, worm *Earthworm, index int, report func(int, string)) string {
	ctx, cancel := context.WithCancel(ctx)
	defer cancel()
	incoming := make(chan receivedPacket, 8)
	readerDone := make(chan struct{})
	worm.Connection.SetReadLimit(2 * 1024 * 1024)
	go func() {
		defer close(readerDone)
		for {
			kind, data, err := worm.Connection.ReadMessage()
			select {
			case incoming <- receivedPacket{kind, data, err}:
			case <-ctx.Done():
				return
			}
			if err != nil {
				return
			}
		}
	}()
	defer func() { cancel(); _ = worm.Connection.Close(); <-readerDone }()
	worm.SendPacket([]byte{99}) // original HELLO
	tick := time.NewTicker(50 * time.Millisecond)
	defer tick.Stop()
	protocol := nativeProtocol{}
	initialized := false
	boostSent := false
	lastBoost := false
	connectedAt := time.Now()
	for worm.IsConnected && !worm.IsDead {
		select {
		case <-ctx.Done():
			return "stopped"
		case packet := <-incoming:
			if packet.err != nil {
				if ctx.Err() != nil {
					return "stopped"
				}
				e.reportError(index, packet.err)
				if state := admissionFailure(packet.err); state != "" {
					return state
				}
				if !initialized {
					return "handshake_rejected"
				}
				return "connection_closed"
			}
			if packet.kind != websocket.BinaryMessage {
				continue
			}
			protocol.receive(e.manager, worm, packet.data)
			if worm.IsInitialized && worm.Identifier != 0 && !initialized {
				initialized = true
				report(index, "active")
			}
		case <-tick.C:
			if !initialized && time.Since(connectedAt) > 20*time.Second {
				return "handshake_timeout"
			}
			if initialized {
				control := e.Target.Control()
				angle := control.Heading(float64(worm.PositionX), float64(worm.PositionY), index, e.total)
				units := 250.0
				if protocol.modern {
					units = 251
				}
				worm.CurrentAngle = math.Min(units-1, math.Round(math.Mod(angle*units/(2*math.Pi)+units*2, units)))
				if !boostSent || lastBoost != control.Boost {
					packet := byte(254)
					if control.Boost {
						packet = 253
					}
					worm.SendPacket([]byte{packet})
					boostSent = true
					lastBoost = control.Boost
				}
				worm.updateState(time.Now(), 0)
			}
		}
	}
	if ctx.Err() != nil {
		return "stopped"
	}
	if initialized && worm.IsDead {
		return "respawning"
	}
	return "connection_closed"
}
func validNativePacket(data []byte) bool {
	if len(data) < 3 {
		return false
	}
	minimum := 3
	switch data[2] {
	case '6':
		minimum = 65
	case 's':
		minimum = 31
	case 'n', 'g':
		minimum = 9
	case 'G', 'N':
		minimum = 7
	}
	return len(data) >= minimum
}
