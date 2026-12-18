// Styles share the existing food quad and preserve the server's position and fade.
float4 styled_food(float2 uv, float4 color, float flicker, float style) {
  float2 q=uv*2-1;
  float d=length(q);
  float aa=max(fwidth(d),0.002);
  float light=max(color.r,max(color.g,color.b));
  if(style<1.5) {
    float edge=abs(q.x)+abs(q.y);
    float mask=1-smoothstep(.52-aa,.52+aa,edge);
    float facet=q.y<0 ? (q.x<0 ? 1.0 : .76) : (q.x<0 ? .60 : .84);
    float rim=smoothstep(.34,.49,edge)*.15;
    float shine=pow(saturate(1-length(q-float2(-.12,-.18))*6),3)*(.35+.2*flicker);
    return float4(color.rgb*facet+light*(rim+shine),color.a*mask);
  }
  if(style<2.5) {
    float core=1-smoothstep(.25-aa,.36+aa,d);
    float glow=exp(-d*d*6)*(1-smoothstep(.80,1.0,d));
    float3 rgb=color.rgb+light*core*.50;
    return float4(rgb,color.a*saturate(core*.85+glow*.42));
  }
  float mask=1-smoothstep(.48-aa,.48+aa,d);
  float3 pastel=lerp(color.rgb,float3(light,light,light),.48);
  float shade=.78+.22*saturate(1-length(q-float2(-.12,-.16))*1.5);
  return float4(pastel*shade,color.a*mask);
}
