shader_type spatial;
uniform sampler2D mirror : source_color;
float wave(vec2 p){ return sin(p.x*0.7+TIME)*0.5+sin(p.y*0.9-TIME*1.3)*0.5; }
varying vec2 w;
void vertex(){ w=(MODEL_MATRIX*vec4(VERTEX,1.0)).xz; }
void fragment(){
	vec2 d=vec2(wave(w*2.0),wave(w.yx*2.0))*0.008;
	ALBEDO=vec3(0.02,0.07,0.1); ROUGHNESS=0.1;
	EMISSION=texture(mirror,vec2(1.0-SCREEN_UV.x,SCREEN_UV.y)+d).rgb*0.6; // planar reflection
}
