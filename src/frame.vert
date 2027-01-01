#version 450
// SPDX-License-Identifier: MIT
// A corner of the picture: where it goes, in clip space, and the size of one of its pixels on the screen; then where
// it is in the picture, in its pixels, and the picture's size upside down.
layout(location = 0) in vec4 a_position_scale;
layout(location = 2) in vec4 a_texel_size;
layout(location = 0) out vec4 v_texel_size;
layout(location = 1) out vec2 v_scale;

void main()
{
	gl_Position = vec4(a_position_scale.xy, 0.0, 1.0);
	v_texel_size = a_texel_size;
	v_scale = a_position_scale.zw;
}
