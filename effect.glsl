
// Trace short rays toward the upper left in projected coordinates.
// Fade at depth discontinuities and limit the thickness of occluders.
float contact(vec2 uv) {
    float z=texture(depthMap,uv).r;
    if(z>=0.99999 || z<=0.00001) return 0.;
    float slope=max(0.000012, (1.-z)*0.004);
    float hit=0.;
    for(int i=1;i<=10;i++) {
        float t=float(i);
        vec2 q=uv+vec2(-0.0009,0.0012)*t;
        float separation=(z-slope*t)-texture(depthMap,q).r;
        float weight=smoothstep(slope,3.*slope,separation)
                     *(1.-smoothstep(12.*slope,38.*slope,separation));
        hit=max(hit,weight*(1.-t/12.));
    }
    return hit;
}
layout(location=0) uniform vec4 drive;
layout(location=1) uniform vec4 rt;
layout(binding=2) uniform sampler2D lighting;
void main() {
    vec2 uv=gl_FragCoord.xy/vec2(1920,1080);
    vec2 size=textureSize(scene,0);
    if(size.x==600.) {
        vec2 xy=gl_FragCoord.xy-(gl_FragCoord.y>500.?vec2(28,980):vec2(660,16));
        vec3 base=texelFetch(scene,ivec2(xy)+ivec2(0,int(drive.z)*64),0).rgb;
        vec2 p=(xy-vec2(34.,32.))/(18.+sin(6.283*drive.w));
        float r=length(p);
        vec3 orb=mix(vec3(.05,.29,.93),vec3(.18,1.,.94),clamp(.45+p.y*.55,0.,1.));
        orb+=vec3(.72)*exp(-12.*dot(p-vec2(-.28,.36),p-vec2(-.28,.36)));
        base+=vec3(0,.38,.68)*exp(-4.*abs(r-1.));
        outColor=vec4(mix(orb,base,smoothstep(.94,1.,r)),1.);
        return;
    }
    if(size.x==900.) {
        outColor=texelFetch(scene,ivec2(gl_FragCoord.xy)-ivec2(510,34),0);
        return;
    }
    if(size.x==220.) {
        outColor=texelFetch(scene,ivec2(gl_FragCoord.xy)-ivec2(1690,230),0);
        return;
    }
    vec3 rgb;
    if(size.x<1920.) {
        uvec4 a,b,c,d;
        FsrEasuCon(a,b,c,d,size.x,size.y,size.x,size.y,1920.,1080.);
        FsrEasuF(rgb,uvec2(gl_FragCoord.xy),a,b,c,d);
    } else rgb=texture(scene,uv).rgb;
    // Wet-surface screen reflections fade at edges, foreground and the HUD.
    vec2 centered=uv-.5;
    float road=(1.-smoothstep(.29,.48,uv.y))*smoothstep(.065,.19,uv.y);
    float outside=smoothstep(.085,.155,abs(centered.x));
    float neutral=1.-smoothstep(.045,.17,max(rgb.r,rgb.g)-min(rgb.b,min(rgb.r,rgb.g)));
    float film=road*outside*neutral;
    if(film>.01 && drive.y>.5) {
        vec2 q=vec2(uv.x,.955-uv.y+.003*sin(uv.y*860.+uv.x*25.));
        vec3 reflection=(texture(scene,q).rgb*2.+texture(scene,q+vec2(0,.008)).rgb+texture(scene,q-vec2(0,.008)).rgb)*.25;
        rgb=mix(rgb*.87,reflection,.26*film);
    }
    float motion=smoothstep(17.,49.,drive.x)*smoothstep(.25,.56,length(centered));
    if(motion>.01 && uv.y>.17 && uv.y<.82){
        vec2 d=centered*.012*motion;
        rgb=mix(rgb,(texture(scene,uv-d).rgb+texture(scene,uv-2.*d).rgb)*.5,.48*motion);
    }
    if(rt.x>.5 && uv.y>.14 && !(uv.x>.61 && uv.y>.85)){
        vec4 l=texture(lighting,uv);
        float car=1.-smoothstep(.8,1.1,length((uv-vec2(.5,.39))/vec2(.135,.21)));
        float mask=(1.-car)*smoothstep(.5,1.,l.a);
        vec3 daylight=mix(vec3(.71,.77,.88),vec3(1.13,1.09,1.015),l.r);
        if(rt.y==3.)daylight=mix(vec3(.86),vec3(1.),l.g);
        rgb*=mix(vec3(1.),daylight,mask*.78);
        float varnish=drive.y>.5?.17:.035;
        rgb+=vec3(.56,.72,.96)*l.g*mask*mix(.045,varnish,l.b)*neutral;
    }
    vec3 graded=(rgb-.45)*1.045+.45;
    graded=mix(vec3(dot(graded,vec3(.2126,.7152,.0722))),graded,1.07);
    outColor=vec4(graded*(1.-.32*contact(uv)),1.);
}
