// Луч (BeamEffect): текстура повторяется вдоль полосы и бежит от стрелка к цели.
shader_type spatial;
render_mode unshaded, cull_disabled, depth_draw_never, blend_mix;

uniform sampler2D tex : source_color, repeat_enable, filter_linear;
uniform float repeat = 1.0;
uniform float scroll = 0.0;

void fragment() {
	vec4 c = texture(tex, vec2(UV.x, UV.y * repeat + scroll));
	ALBEDO = c.rgb;
	ALPHA = c.a;
}
