#version 450
layout(set=0,binding=0) uniform texture2D sourceImage;
layout(set=0,binding=1) uniform sampler sourceSampler;
layout(push_constant) uniform Present {
    layout(offset=16) ivec2 origin;
    vec2 pixelSize;
    vec4 grade; // reciprocal gamma, contrast, saturation, vibrance
    uint effects; // bit 0 grading, bit 1 sharpening
} pc;
layout(location=0) out vec4 outputColor;
vec3 sampleAt(vec2 uv) {
    return textureLod(sampler2D(sourceImage,sourceSampler),uv,0.0).rgb;
}
// FidelityFX CAS sharpen-only kernel, with soft min/max over the 3x3 footprint.
vec3 sharpen(vec2 uv, vec3 center) {
    vec2 stepSize=1.0/vec2(textureSize(sampler2D(sourceImage,sourceSampler),0));
    vec2 x=vec2(stepSize.x,0), y=vec2(0,stepSize.y);
    vec3 n=sampleAt(uv-y), s=sampleAt(uv+y), e=sampleAt(uv+x), w=sampleAt(uv-x);
    vec3 lo=min(center,min(min(n,s),min(e,w))), hi=max(center,max(max(n,s),max(e,w)));
    vec3 nw=sampleAt(uv-x-y), ne=sampleAt(uv+x-y), sw=sampleAt(uv-x+y), se=sampleAt(uv+x+y);
    lo+=min(lo,min(min(nw,ne),min(sw,se)));
    hi+=max(hi,max(max(nw,ne),max(sw,se)));
    vec3 weight=-sqrt(clamp(min(lo,2.0-hi)/max(hi,vec3(1e-5)),0.0,1.0))/7.0;
    return clamp((center+weight*(n+s+e+w))/(1.0+4.0*weight),0.0,1.0);
}
void main() {
    ivec2 pixel=ivec2(gl_FragCoord.xy)-pc.origin;
    vec2 uv=(vec2(pixel)+0.5)*pc.pixelSize;
    vec3 c=sampleAt(uv);
    if ((pc.effects & 2u)!=0u) c=sharpen(uv,c);
    if ((pc.effects & 1u)!=0u) {
        c=pow(max(c,0.0),vec3(pc.grade.x));
        c=(c-0.5)*pc.grade.y+0.5;
        vec3 luma=vec3(dot(c,vec3(0.2126,0.7152,0.0722)));
        c=mix(luma,c,pc.grade.z);
        float chroma=clamp(max(c.r,max(c.g,c.b))-min(c.r,min(c.g,c.b)),0.0,1.0);
        c=clamp(mix(luma,c,1.0+pc.grade.w*(1.0-chroma)),0.0,1.0);
    }
#ifdef DITHER
    c=clamp(c+noise[(pixel.y&15)*16+(pixel.x&15)],0.0,1.0);
#endif
    outputColor=vec4(c,1.0);
}
