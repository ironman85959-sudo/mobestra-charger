shader_type canvas_item;
uniform sampler2D screen : hint_screen_texture;
void fragment(){
	vec3 c=texture(screen,SCREEN_UV).rgb;
	float n=fract(sin(dot(SCREEN_UV+fract(TIME),vec2(12.9898,78.233)))*43758.5453);
	c+=(n-0.5)*0.05;
	COLOR=vec4(c*(1.0-0.35*pow(distance(SCREEN_UV,vec2(0.5)),2.0)),1.0);
}
