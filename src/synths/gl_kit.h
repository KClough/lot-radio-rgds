// Small OpenGL ES helpers for the light synths. Textures here have their first row at the top, as the machines and Metal do;
// only what goes to the screen is turned over, because the canvas expects a picture as OpenGL makes it.
#pragma once
#include <GLES3/gl31.h>
#include <string>

namespace gl
{
	GLuint compile(GLenum kind, const std::string& source, std::string& why);
	GLuint link(GLuint a, GLuint b, std::string& why);		// takes the shaders away
	GLuint program(const std::string& vertex, const std::string& fragment, std::string& why);
	extern const char* const Corner;		// a vertex shader for one triangle over everything: out vec2 uv, (0, 0) at the first row

	struct Target		// a texture that can be drawn into
	{
		GLuint tex = 0, fbo = 0;
		int w = 0, h = 0;
		bool make(int w, int h, GLenum format, GLenum filter = GL_LINEAR);
		void drop();
	};
	GLuint texture(int w, int h, GLenum format, GLenum filter);		// fixed size

	// A picture over a whole framebuffer, cut to keep its shape. sharp: with the edges of its own large pixels
	class Blit
	{
	public:
		bool start(std::string& why);
		void draw(GLuint tex, int tw, int th, double aspect, bool sharp, bool bgr, GLuint fbo, int w, int h, double outAspect, float alpha = 1);
		void drop();
	private:
		GLuint prog = 0, vao = 0;
		GLint size = -1, screen = -1, part = -1, bgrAt = -1, alphaAt = -1;
	};
}
