#include "gl_kit.h"
#include <algorithm>

namespace gl
{
	const char* const Corner = R"(#version 300 es
out highp vec2 uv;
void main() { vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }
)";

	GLuint compile(GLenum kind, const std::string& source, std::string& why)
	{
		GLuint s = glCreateShader(kind);
		const char* p = source.c_str();
		glShaderSource(s, 1, &p, nullptr);
		glCompileShader(s);
		GLint ok = 0;
		glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
		if (ok) return s;
		char log[2000] = "";
		glGetShaderInfoLog(s, sizeof log, nullptr, log);
		why = log;
		glDeleteShader(s);
		return 0;
	}

	GLuint link(GLuint a, GLuint b, std::string& why)
	{
		if (!a) { if (b) glDeleteShader(b); return 0; }
		GLuint p = glCreateProgram();
		glAttachShader(p, a);
		if (b) glAttachShader(p, b);
		glLinkProgram(p);
		glDeleteShader(a);
		if (b) glDeleteShader(b);
		GLint ok = 0;
		glGetProgramiv(p, GL_LINK_STATUS, &ok);
		if (ok) return p;
		char log[2000] = "";
		glGetProgramInfoLog(p, sizeof log, nullptr, log);
		why = log;
		glDeleteProgram(p);
		return 0;
	}

	GLuint program(const std::string& vertex, const std::string& fragment, std::string& why)
	{
		GLuint v = compile(GL_VERTEX_SHADER, vertex, why);
		if (!v) return 0;
		GLuint f = compile(GL_FRAGMENT_SHADER, fragment, why);
		if (!f) { glDeleteShader(v); return 0; }
		return link(v, f, why);
	}

	GLuint texture(int w, int h, GLenum format, GLenum filter)
	{
		GLuint t = 0;
		glGenTextures(1, &t);
		glBindTexture(GL_TEXTURE_2D, t);
		glTexStorage2D(GL_TEXTURE_2D, 1, format, w, h);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		return t;
	}

	bool Target::make(int nw, int nh, GLenum format, GLenum filter)
	{
		if (tex && w == nw && h == nh) return true;
		drop();
		w = nw; h = nh;
		tex = texture(w, h, format, filter);
		glGenFramebuffers(1, &fbo);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
		if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) { drop(); return false; }
		glClearColor(0, 0, 0, 1);
		glClear(GL_COLOR_BUFFER_BIT);
		return true;
	}

	void Target::drop()
	{
		if (fbo) glDeleteFramebuffers(1, &fbo);
		if (tex) glDeleteTextures(1, &tex);
		fbo = tex = 0;
		w = h = 0;
	}

	bool Blit::start(std::string& why)
	{
		if (prog) return true;
		prog = program(Corner, R"(#version 300 es
precision highp float;
uniform sampler2D t;
uniform vec2 size, screen;
uniform vec4 part;
uniform bool bgr;
uniform float alpha;
in vec2 uv;
out vec4 o;
void main()
{
	vec2 q = part.xy + vec2(uv.x, 1.0 - uv.y) * part.zw;
	if (size.x > 0.0) { vec2 k = max(screen / (size * part.zw), 1.0), p = q * size - 0.5, f = fract(p); q = (floor(p) + 0.5 + clamp((f - 0.5) * k + 0.5, 0.0, 1.0)) / size; }
	vec3 c = texture(t, q).rgb;
	o = vec4(bgr ? c.bgr : c, alpha);
}
)", why);
		if (!prog) return false;
		size = glGetUniformLocation(prog, "size");
		screen = glGetUniformLocation(prog, "screen");
		part = glGetUniformLocation(prog, "part");
		bgrAt = glGetUniformLocation(prog, "bgr");
		alphaAt = glGetUniformLocation(prog, "alpha");
		glGenVertexArrays(1, &vao);
		return true;
	}

	void Blit::draw(GLuint tex, int tw, int th, double aspect, bool sharp, bool bgr, GLuint fbo, int w, int h, double outAspect, float alpha)
	{
		// The part of the picture that fills the screen: its middle
		float pw = 1, ph = 1;
		if (aspect > outAspect) pw = (float)(outAspect / aspect);
		else ph = (float)(aspect / outAspect);
		glBindFramebuffer(GL_FRAMEBUFFER, fbo);
		glViewport(0, 0, w, h);
		glUseProgram(prog);
		glBindVertexArray(vao);
		glDisable(GL_DEPTH_TEST);
		glDisable(GL_CULL_FACE);
		glDisable(GL_SCISSOR_TEST);
		glColorMask(1, 1, 1, 1);
		if (alpha < 1)
		{
			glEnable(GL_BLEND);
			glBlendEquation(GL_FUNC_ADD);
			glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
		}
		else glDisable(GL_BLEND);
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, tex);
		glBindSampler(0, 0);
		glUniform2f(size, sharp ? tw : 0, sharp ? th : 0);
		glUniform2f(screen, w, h);
		if (th < 0) glUniform4f(part, (1 - pw) / 2, (1 + ph) / 2, pw, -ph);		// a texture that is upside down
		else glUniform4f(part, (1 - pw) / 2, (1 - ph) / 2, pw, ph);
		glUniform1i(bgrAt, bgr);
		glUniform1f(alphaAt, alpha);
		glDrawArrays(GL_TRIANGLES, 0, 3);
		glDisable(GL_BLEND);
	}

	void Blit::drop()
	{
		if (prog) glDeleteProgram(prog);
		if (vao) glDeleteVertexArrays(1, &vao);
		prog = vao = 0;
	}
}
