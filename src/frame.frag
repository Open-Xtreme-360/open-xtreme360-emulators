#version 450
// SPDX-License-Identifier: MIT
// Sharp pixels of equal size at any scale: only where two of them share a pixel of the screen do they blend.
layout(location = 0) in vec4 v_texel_size;
layout(location = 1) in vec2 v_scale;
layout(location = 0) out vec4 o_color;
layout(set = 0, binding = 0) uniform sampler2D u_picture;

void main()
{
	vec2 whole = floor(v_texel_size.xy);
	vec2 from_middle = fract(v_texel_size.xy) - 0.5;
	vec2 flat_part = 0.5 - 0.5 / v_scale;
	vec2 blend = (from_middle - clamp(from_middle, -flat_part, flat_part)) * v_scale + 0.5;
	o_color = vec4(texture(u_picture, (whole + blend) * v_texel_size.zw).rgb, 1.0);
}
