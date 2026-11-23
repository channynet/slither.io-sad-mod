package application

import (
	"context"
	"fmt"
	"net/http"
	"net/http/httptest"
	"strings"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	"github.com/fasthttp/websocket"
)

func TestAdmissionRejectionStopsPendingConnections(t *testing.T) {
	for _, code := range []int{401, 403, 429, 1008, 1013} {
		t.Run(fmt.Sprint(code), func(t *testing.T) {
			var attempts atomic.Int32
			s := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
				attempts.Add(1)
				if code < 1000 {
					http.Error(w, "private response body", code)
					return
				}
				c, err := (&websocket.Upgrader{CheckOrigin: func(*http.Request) bool { return true }}).Upgrade(w, r, nil)
				if err != nil {
					return
				}
				defer c.Close()
				c.SetReadDeadline(time.Now().Add(time.Second))
				c.ReadMessage()
				c.WriteControl(websocket.CloseMessage, websocket.FormatCloseMessage(code, "test policy"), time.Now().Add(time.Second))
			}))
			defer s.Close()
			e, err := NewNativeEngine(&ProgramProperties{TotalBots: 100, DirectOnly: true, ServerAddress: s.URL[7:]})
			if err != nil {
				t.Fatal(err)
			}
			e.connectGap = 100 * time.Millisecond
			ctx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
			defer cancel()
			var mu sync.Mutex
			states := make(map[string]int)
			detail := ""
			e.OnError = func(_ int, d string) { mu.Lock(); defer mu.Unlock(); detail = d }
			e.Run(ctx, func(_ int, state string) { mu.Lock(); defer mu.Unlock(); states[state]++ })
			want := "access_denied"
			if code == 429 || code == 1013 {
				want = "rate_limited"
			}
			if ctx.Err() != nil || attempts.Load() != 1 || states[want] != 1 || states["admission_stopped"] != 99 {
				t.Fatalf("admission not stopped: attempts=%d states=%v context=%v", attempts.Load(), states, ctx.Err())
			}
			if !strings.Contains(detail, fmt.Sprint(code)) || strings.Contains(detail, "private response body") {
				t.Fatalf("bad detail: %s", detail)
			}
		})
	}
}

func TestAdmissionStopKeepsExistingWormControllable(t *testing.T) {
	game := newTestServer(t, true, 31)
	var attempts atomic.Int32
	s := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		if attempts.Add(1) == 1 {
			game.server.Config.Handler.ServeHTTP(w, r)
		} else {
			http.Error(w, "denied", 403)
		}
	}))
	defer s.Close()
	e, err := NewNativeEngine(&ProgramProperties{TotalBots: 4, DirectOnly: true, ServerAddress: s.URL[7:]})
	if err != nil {
		t.Fatal(err)
	}
	e.connectGap = 100 * time.Millisecond
	e.Target.Set(2000, 1000)
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	done := make(chan struct{})
	rejected := make(chan struct{}, 1)
	go func() {
		defer close(done)
		e.Run(ctx, func(_ int, state string) {
			if state == "access_denied" {
				rejected <- struct{}{}
			}
		})
	}()
	defer func() { cancel(); <-done }()
	select {
	case <-rejected:
	case <-time.After(3 * time.Second):
		t.Fatal("missing rejection")
	}
	waitAngle(t, game, 0)
	e.Target.Set(1000, 2000)
	waitAngle(t, game, 63)
	if game.live.Load() != 1 || attempts.Load() != 2 {
		t.Fatalf("live=%d attempts=%d", game.live.Load(), attempts.Load())
	}
}

func TestHealthyRespawnsDoNotAccumulateBackoff(t *testing.T) {
	s := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		c, err := (&websocket.Upgrader{CheckOrigin: func(*http.Request) bool { return true }}).Upgrade(w, r, nil)
		if err != nil {
			return
		}
		defer c.Close()
		c.SetReadDeadline(time.Now().Add(3 * time.Second))
		if _, _, err = c.ReadMessage(); err != nil {
			return
		}
		c.WriteMessage(websocket.BinaryMessage, append([]byte{'6'}, []byte(strings.Repeat("a", 56))...))
		for i := 0; i < 2; i++ {
			if _, _, err = c.ReadMessage(); err != nil {
				return
			}
		}
		init := make([]byte, 25)
		init[0] = 'a'
		init[23] = 31
		init[24] = 42
		snake := make([]byte, 29)
		snake[0] = 's'
		snake[2] = 1
		c.WriteMessage(websocket.BinaryMessage, init)
		c.WriteMessage(websocket.BinaryMessage, snake)
		c.WriteMessage(websocket.BinaryMessage, []byte{'v'})
		for {
			if _, _, err = c.ReadMessage(); err != nil {
				return
			}
		}
	}))
	defer s.Close()
	e, err := NewNativeEngine(&ProgramProperties{TotalBots: 1, DirectOnly: true, ServerAddress: s.URL[7:]})
	if err != nil {
		t.Fatal(err)
	}
	ctx, cancel := context.WithTimeout(context.Background(), 7*time.Second)
	defer cancel()
	count := 0
	e.Run(ctx, func(_ int, state string) {
		if state == "active" {
			count++
			if count == 5 {
				cancel()
			}
		}
	})
	if count != 5 {
		t.Fatalf("healthy deaths accumulated retry delays: only %d spawns", count)
	}
}
