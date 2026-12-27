#version 460
// The display trial's squares: six vertices each, placed from their number.
layout(std140, binding = 0) uniform Scene { vec4 time; };
layout(location = 0) out vec4 colour;

const vec2 CORNERS[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(1, 1), vec2(0, 0), vec2(1, 1), vec2(0, 1));

void main()
{
    float i = float(gl_InstanceID);
    vec2 drift = vec2(0.03 + 0.05 * fract(i * 0.37), 0.02 + 0.04 * fract(i * 0.71));
    vec2 place = fract(vec2(i * 0.1371, i * 0.2917) + time.x * drift);
    float side = 0.05 + 0.10 * fract(i * 0.53);
    vec2 at = place * (1.0 + side) - side + CORNERS[gl_VertexID] * side * vec2(0.5625, 1.0);
    gl_Position = vec4(at * 2.0 - 1.0, 0.0, 1.0);
    colour = vec4(0.25 + 0.5 * fract(i * 0.11), 0.55 + 0.4 * fract(i * 0.23), 0.7 + 0.3 * fract(i * 0.41), 0.35);
}
