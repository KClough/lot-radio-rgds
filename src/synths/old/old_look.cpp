#include "old_look.h"
#include <algorithm>
#include <cmath>

namespace
{
	const char* const Head = "#version 300 es\nprecision highp float;\nin vec2 uv;\nout vec4 o;\n";
	// The picture's bytes are blue, green, red: .bgr puts them right
	const char* const Source[4] = {
		// the trail before, a little larger about the light, darker, and drawn toward the picture's colour; this picture's bright points on top
		R"(
uniform sampler2D before, picture; uniform vec2 centre; uniform float zoom, fade, tint; uniform vec3 colour;
void main() {
	vec2 q = (uv - centre) * zoom + centre;
	vec3 t = all(greaterThanEqual(q, vec2(0.0))) && all(lessThanEqual(q, vec2(1.0))) ? texture(before, q).rgb * fade : vec3(0.0);
	float l = max(t.r, max(t.g, t.b)); t = mix(t, l * colour, tint);
	vec3 c = texture(picture, uv).bgr; float b = max(c.r, max(c.g, c.b));
	o = vec4(max(c * smoothstep(0.08, 0.2, b), t), 1.0);
})",
		// the glow: picture and trail together, small, then blurred one way and the other
		R"(
uniform sampler2D picture, trail;
void main() {
	vec2 d = 0.25 / vec2(240.0, 135.0); vec3 s = vec3(0.0);
	for (int i = 0; i < 4; ++i) { vec2 p = uv + d * vec2((i & 1) != 0 ? 1.0 : -1.0, (i & 2) != 0 ? 1.0 : -1.0); vec3 a = texture(picture, p).bgr, b = texture(trail, p).rgb; s += a * a + b * b * 0.5; }
	o = vec4(s * 0.25, 1.0);
})",
		R"(
uniform sampler2D t; uniform vec2 way;
void main() {
	vec3 s = texture(t, uv).rgb * 0.16;
	s += (texture(t, uv + way * 1.4).rgb + texture(t, uv - way * 1.4).rgb) * 0.28;
	s += (texture(t, uv + way * 3.3).rgb + texture(t, uv - way * 3.3).rgb) * 0.1;
	s += (texture(t, uv + way * 5.3).rgb + texture(t, uv - way * 5.3).rgb) * 0.03;
	s += (texture(t, uv + way * 7.4).rgb + texture(t, uv - way * 7.4).rgb) * 0.01;
	o = vec4(s, 1.0);
})",
		// one of the machine's points: soft at its edges, and its line a little darker toward the next one, the less the brighter it is.
		// lines: 0 on a screen with too few rows for that, where the rows would make a pattern of their own
		R"(
uniform sampler2D picture, trail, glow; uniform float lines;
void main() {
	vec2 at = vec2(uv.x, 1.0 - uv.y), size = vec2(textureSize(picture, 0)), p = at * size - 0.5, f = fract(p);
	vec3 c = texture(picture, (floor(p) + 0.5 + smoothstep(0.15, 0.85, f)) / size).bgr;
	float b = max(c.r, max(c.g, c.b)), y = f.y - 0.5;
	c *= 1.0 - 0.35 * lines * (1.0 - 0.6 * b) * (1.0 - 4.0 * y * y);
	vec3 t = texture(trail, at).rgb * 0.9 * (1.0 - smoothstep(0.04, 0.3, b));
	vec3 g = sqrt(max(texture(glow, at).rgb, 0.0)); g *= g * 1.1;
	o = vec4(1.0 - (1.0 - clamp(c, 0.0, 1.0)) * (1.0 - clamp(t, 0.0, 1.0)) * (1.0 - clamp(g, 0.0, 1.0)), 1.0);
})"};
	void bind(GLuint prog, int unit, const char* name, GLuint tex)
	{
		glActiveTexture(GL_TEXTURE0 + unit);
		glBindTexture(GL_TEXTURE_2D, tex);
		glBindSampler(unit, 0);
		glUniform1i(glGetUniformLocation(prog, name), unit);
	}
}

bool OldLook::start(std::string& why)
{
	if (vao) return true;
	for (int i = 0; i < 4; i++) if (!(prog[i] = gl::program(gl::Corner, std::string(Head) + Source[i], why))) return false;
	// Half floats: a trail fades to nothing, and in no visible steps
	for (int i = 0; i < 2; i++)
	{
		if (!trail[i].make(480, 270, GL_RGBA16F) && !trail[i].make(480, 270, GL_RGBA8)) { why = "no trail"; return false; }
		if (!glow[i].make(240, 135, GL_RGBA16F) && !glow[i].make(240, 135, GL_RGBA8)) { why = "no glow"; return false; }
	}
	glGenVertexArrays(1, &vao);
	return true;
}

void OldLook::drop()
{
	for (GLuint& p : prog) { if (p) glDeleteProgram(p); p = 0; }
	for (auto* t : {&trail[0], &trail[1], &glow[0], &glow[1]}) t->drop();
	if (picture) glDeleteTextures(1, &picture);
	if (vao) glDeleteVertexArrays(1, &vao);
	picture = vao = 0;
	pw = ph = 0;
	fresh = true;
}

void OldLook::next(const uint32_t* pixels, int w, int h, float x, float y, float hue, float dt)
{
	if (w != pw || h != ph)
	{
		if (picture) glDeleteTextures(1, &picture);
		picture = gl::texture(pw = w, ph = h, GL_RGBA8, GL_LINEAR);
	}
	glActiveTexture(GL_TEXTURE0);
	glBindTexture(GL_TEXTURE_2D, picture);
	glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
	glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels);

	if (std::fabs(x - lx) > 0.3f || std::fabs(y - ly) > 0.3f) lx = x, ly = y;		// the light went round an edge
	const float near = 1 - std::exp(-dt / 0.08f);
	lx += (x - lx) * near; ly += (y - ly) * near;
	if (hue >= 0)
	{
		if (colour < 0) colour = hue;
		float d = hue - colour;
		d -= std::round(d);
		colour += d * (1 - std::exp(-dt / 0.6f));
		colour -= std::floor(colour);
	}
	float c[3] = {1, 1, 1};
	if (colour >= 0) for (int i = 0; i < 3; i++) c[i] = std::clamp(std::fabs(std::fmod(colour * 6 + (i == 0 ? 0.f : i == 1 ? 4.f : 2.f), 6.f) - 3) - 1, 0.f, 1.f);

	glDisable(GL_BLEND); glDisable(GL_DEPTH_TEST); glDisable(GL_CULL_FACE); glDisable(GL_SCISSOR_TEST);
	glColorMask(1, 1, 1, 1);
	glBindVertexArray(vao);
	auto to = [](gl::Target& t) { glBindFramebuffer(GL_FRAMEBUFFER, t.fbo); glViewport(0, 0, t.w, t.h); };
	if (fresh) { to(trail[turn]); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT); fresh = false; }
	GLuint old = trail[turn].tex;
	turn ^= 1;
	to(trail[turn]);
	GLuint p = prog[0];
	glUseProgram(p);
	bind(p, 0, "before", old);
	bind(p, 1, "picture", picture);
	glUniform2f(glGetUniformLocation(p, "centre"), lx, ly);
	glUniform1f(glGetUniformLocation(p, "zoom"), std::exp(-0.25f * dt));
	glUniform1f(glGetUniformLocation(p, "fade"), std::pow(0.5f, dt / length));
	glUniform1f(glGetUniformLocation(p, "tint"), colour < 0 ? 0 : 1 - std::pow(0.7f, dt * 50));
	glUniform3fv(glGetUniformLocation(p, "colour"), 1, c);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	to(glow[0]);
	glUseProgram(p = prog[1]);
	bind(p, 0, "picture", picture);
	bind(p, 1, "trail", trail[turn].tex);
	glDrawArrays(GL_TRIANGLES, 0, 3);
	glUseProgram(p = prog[2]);
	for (int i = 0; i < 2; i++)
	{
		to(glow[1 - i]);
		bind(p, 0, "t", glow[i].tex);
		glUniform2f(glGetUniformLocation(p, "way"), i ? 0 : 1 / 240.f, i ? 1 / 135.f : 0);
		glDrawArrays(GL_TRIANGLES, 0, 3);
	}
}

void OldLook::draw(GLuint fbo, int w, int h)
{
	if (!picture) return;
	GLuint p = prog[3];
	glDisable(GL_BLEND);
	glBindVertexArray(vao);
	glBindFramebuffer(GL_FRAMEBUFFER, fbo);
	glViewport(0, 0, w, h);
	glUseProgram(p);
	bind(p, 0, "picture", picture);
	bind(p, 1, "trail", trail[turn].tex);
	bind(p, 2, "glow", glow[0].tex);
	glUniform1f(glGetUniformLocation(p, "lines"), std::clamp((float)h / ph - 2.5f, 0.f, 1.f));
	glDrawArrays(GL_TRIANGLES, 0, 3);
}

float OldHue(const uint32_t* p, int n)
{
	float x = 0, y = 0;
	int many = 0;
	for (int i = 0; i < n; i += 5)
	{
		const int r = p[i] >> 16 & 255, g = p[i] >> 8 & 255, b = p[i] & 255, hi = std::max({r, g, b}), lo = std::min({r, g, b}), d = hi - lo;
		if (hi < 64 || d * 10 < hi * 3) continue;
		float h = hi == r ? float(g - b) / d : hi == g ? 2 + float(b - r) / d : 4 + float(r - g) / d;
		h *= float(M_PI / 3);
		x += std::cos(h); y += std::sin(h);
		++many;
	}
	if (many < 8 || std::hypot(x, y) < 0.1f * many) return -1;		// no colour of its own, or all of them
	const float h = std::atan2(y, x) / float(2 * M_PI);
	return h - std::floor(h);
}
