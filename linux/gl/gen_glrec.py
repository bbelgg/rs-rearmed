#!/usr/bin/env python3
"""The recorder's wrappers and the replayer's calls, for linux/gl/glrec.c and linux/gl/test/glreplay.c.

    python3 linux/gl/gen_glrec.py HEADERS_DIR OUT_RECORD.inc OUT_REPLAY.inc

A recording is the stream of OpenGL calls libRSSystemGL hands to the driver (every call of the game's, the shell's
passes' and picture_gl.c's own), so the same frames can be drawn again by another driver, or by the OpenGL ES layer
(gles.c), and the pictures compared pixel by pixel. A recording has the game's textures and shaders in it: it stays on
the PC it was made on.
"""
import re
import sys

# name: what its pointers are. in:EXPR bytes read, names:KIND ids read, out:KIND ids made, str a C string
SPEC = {
    "glActiveTexture": {}, "glAlphaFunc": {}, "glAttachShader": {}, "glBindAttribLocation": {"name": "str"},
    "glBindBuffer": {}, "glBindFramebuffer": {}, "glBindRenderbuffer": {}, "glBindTexture": {}, "glBindVertexArray": {},
    "glBlendColor": {}, "glBlendEquation": {}, "glBlendFunc": {}, "glBlendFuncSeparate": {},
    "glBlendEquationSeparate": {}, "glBlitFramebuffer": {},
    "glBufferData": {"data": "in:size"}, "glBufferSubData": {"data": "in:size"}, "glClear": {}, "glClearColor": {},
    "glClearDepth": {}, "glClearStencil": {}, "glColorMask": {}, "glCompileShader": {},
    "glCompressedTexImage2D": {"data": "in:imageSize"}, "glCompressedTexSubImage2D": {"data": "in:imageSize"},
    "glCopyTexSubImage2D": {}, "glCullFace": {}, "glDeleteShader": {}, "glDeleteProgram": {},
    "glDeleteBuffers": {"buffers": "in:n*4"}, "glDeleteFramebuffers": {"framebuffers": "in:n*4"},
    "glDeleteRenderbuffers": {"renderbuffers": "in:n*4"}, "glDeleteTextures": {"textures": "in:n*4"},
    "glDeleteVertexArrays": {"arrays": "in:n*4"}, "glDepthFunc": {}, "glDepthMask": {}, "glDisable": {},
    "glDisableVertexAttribArray": {}, "glDrawArrays": {}, "glDrawArraysInstanced": {}, "glDrawBuffer": {},
    "glDrawElements": {"indices": "index:count"}, "glDrawElementsInstanced": {"indices": "index:count"},
    "glEnable": {}, "glEnableVertexAttribArray": {}, "glFramebufferRenderbuffer": {}, "glFramebufferTexture2D": {},
    "glFrontFace": {}, "glGenerateMipmap": {},
    "glGenBuffers": {"buffers": "out:n*4"}, "glGenFramebuffers": {"framebuffers": "out:n*4"},
    "glGenRenderbuffers": {"renderbuffers": "out:n*4"}, "glGenTextures": {"textures": "out:n*4"},
    "glGenVertexArrays": {"arrays": "out:n*4"}, "glCreateProgram": {}, "glCreateShader": {},
    "glGetUniformLocation": {"name": "str"}, "glLinkProgram": {}, "glPixelStorei": {}, "glPolygonMode": {},
    "glReadBuffer": {}, "glReadPixels": {"pixels": "read"}, "glRenderbufferStorage": {},
    "glRenderbufferStorageMultisample": {}, "glScissor": {}, "glStencilFunc": {}, "glStencilFuncSeparate": {},
    "glStencilMask": {}, "glStencilMaskSeparate": {}, "glStencilOp": {}, "glTexParameterf": {}, "glTexParameteri": {},
    "glTexImage2D": {"pixels": "image:width,height,1"}, "glTexSubImage2D": {"pixels": "image:width,height,1"},
    "glTexImage1D": {"pixels": "image:width,1,1"}, "glTexImage3D": {"pixels": "image:width,height,depth"},
    "glUniform1f": {}, "glUniform2f": {}, "glUniform3f": {}, "glUniform4f": {}, "glUniform1i": {},
    "glUniform1fv": {"value": "in:count*4"}, "glUniform2fv": {"value": "in:count*8"},
    "glUniform3fv": {"value": "in:count*12"}, "glUniform4fv": {"value": "in:count*16"},
    "glUniform1iv": {"value": "in:count*4"}, "glUniformMatrix4fv": {"value": "in:count*64"}, "glUseProgram": {},
    "glVertexAttribDivisor": {}, "glVertexAttribPointer": {"pointer": "attrib"}, "glViewport": {},
    "glPointSize": {}, "glFinish": {}, "glFlush": {}, "glTextureBarrier": {},
}
HAND = ["glShaderSource", "glMapBuffer", "glMapBufferRange", "glUnmapBuffer"]  # glrec.c's own
ALIAS = {"glDrawArraysInstancedARB": "glDrawArraysInstanced", "glDrawElementsInstancedARB": "glDrawElementsInstanced",
         "glVertexAttribDivisorARB": "glVertexAttribDivisor", "glTextureBarrierNV": "glTextureBarrier"}


def protos(d):
    out = {}
    for f in ("gl.h", "glext.h"):
        for line in open("%s/%s" % (d, f)):
            m = re.match(r"^\s*GLAPI\s+(.*?)\s*APIENTRY\s+(gl\w+)\s*\((.*?)\)\s*;", line)
            if m and m.group(2) not in out:
                ps = []
                if "[" in m.group(3):
                    continue
                for p in m.group(3).split(","):
                    p = p.strip()
                    if p in ("void", ""):
                        continue
                    q = re.match(r"^(.*?)(\w+)$", p)
                    ps.append((q.group(1).strip(), q.group(2)))
                out[m.group(2)] = (m.group(1).strip(), ps)
    return out


def main(argv):
    pro = protos(argv[1])
    names = sorted(SPEC)
    # gl.h names some parameters otherwise
    ren = {"glTexImage2D": "pixels", "glTexSubImage2D": "pixels", "glTexImage1D": "pixels", "glTexImage3D": "pixels"}
    r, p = [], []
    ids = ["R_END"] + ["R_" + n for n in names] + ["R_" + n for n in HAND] + ["R_FRAME", "R_CONTEXT", "R_WINDOW"]
    r.append("enum { %s };" % ", ".join(ids))
    p.append(r[0])
    for i, n in enumerate(names):
        ret, ps = pro[n]
        spec = SPEC[n]
        ptr = [(t, a) for t, a in ps if "*" in t]
        want = list(spec.values())
        if len(ptr) != len(want):
            raise SystemExit("%s: pointers %r, spec %r" % (n, ptr, spec))
        sig = ", ".join("%s %s" % x for x in ps) or "void"
        args = ", ".join(a for _, a in ps)
        real = "static __typeof__(%s) *real; if (!real) real = (__typeof__(real))rec_driver(\"%s\");" % (n, n)
        r.append("static %s rec_%s(%s) {" % (ret, n, sig))
        r.append("  " + real)
        isret = ret != "void"
        body = []
        body.append("  pthread_mutex_lock(&rec_mu); rec_context();")
        r += body
        # (the call first: what it returns is recorded)
        r.append("  " + ("%s rv = " % ret if isret else "") + "real(%s);" % args)
        r.append("  rec_u32(R_%s);" % n)
        for t, a in ps:
            if "*" in t:
                continue
            if t in ("GLfloat", "GLclampf"):
                r.append("  rec_f32(%s);" % a)
            elif t in ("GLdouble", "GLclampd"):
                r.append("  rec_f64(%s);" % a)
            elif t in ("GLsizeiptr", "GLintptr"):
                r.append("  rec_u64((uint64_t)%s);" % a)
            else:
                r.append("  rec_u32((uint32_t)%s);" % a)
        if isret:
            r.append("  rec_u32((uint32_t)rv);")
        pc = []
        pc.append("case R_%s: {" % n)
        pc.append("  static __typeof__(%s) *real; if (!real) real = (__typeof__(real))driver(\"%s\");" % (n, n))
        for t, a in ps:
            if "*" in t:
                continue
            if t in ("GLfloat", "GLclampf"):
                pc.append("  float %s = get_f32();" % a)
            elif t in ("GLdouble", "GLclampd"):
                pc.append("  double %s = get_f64();" % a)
            elif t in ("GLsizeiptr", "GLintptr"):
                pc.append("  int64_t %s = (int64_t)get_u64();" % a)
            else:
                pc.append("  %s %s = (%s)get_u32();" % (t, a, t))
        if isret:
            pc.append("  uint32_t was = get_u32(); (void)was;")
        for (t, a), w in zip(ptr, want):
            kind, _, x = w.partition(":")
            ex = re.sub(r"\b(n|count|size|imageSize|width|height|depth|type|format)\b", r"\1", x)
            if kind == "str":
                r.append("  rec_blob(%s, strlen(%s) + 1);" % (a, a))
                pc.append("  const void *%s = get_blob(NULL);" % a)
            elif kind == "in" or kind == "out":
                r.append("  rec_blob(%s, (size_t)(%s));" % (a, ex))
                if kind == "in":
                    pc.append("  const void *%s = get_blob(NULL);" % a)
                else:
                    pc.append("  const uint32_t *%s = get_blob(NULL); uint32_t made[256];" % a)
            elif kind == "index":
                r.append("  rec_index(%s, count, type);" % a)
                pc.append("  const void *%s = get_ptr();" % a)
            elif kind == "attrib":
                r.append("  rec_attrib(%s);" % a)
                pc.append("  const void *%s = get_ptr();" % a)
            elif kind == "image":
                r.append("  rec_image(%s, %s, format, type);" % (a, ex))
                pc.append("  const void *%s = get_ptr();" % a)
            elif kind == "read":
                pc.append("  void *%s = scratch((size_t)width * (size_t)height * 16 + 64);" % a)
        r.append("  pthread_mutex_unlock(&rec_mu);")
        if isret:
            r.append("  return rv;")
        r.append("}")
        # replay: the names mapped
        maps = {"texture": "M_TEX", "buffer": "M_BUF", "framebuffer": "M_FBO", "renderbuffer": "M_RBO",
                "array": "M_VAO", "program": "M_PRG", "shader": "M_SHD"}
        for t, a in ps:
            if a in maps and t == "GLuint":
                pc.append("  %s = mapped(%s, %s);" % (a, maps[a], a))
            if a == "location" and t == "GLint":
                pc.append("  location = location_of(location);")
        plural = {"glDeleteBuffers": "M_BUF", "glDeleteFramebuffers": "M_FBO", "glDeleteRenderbuffers": "M_RBO",
                  "glDeleteTextures": "M_TEX", "glDeleteVertexArrays": "M_VAO"}
        gen = {k.replace("Delete", "Gen"): v for k, v in plural.items()}
        if n in plural:
            a = ptr[0][1]
            pc.append("  uint32_t list[256]; if (n > 256) n = 256; for (int i = 0; i < n; i++) list[i] = mapped(%s, ((const uint32_t *)%s)[i]);" % (plural[n], a))
            pc.append("  real(n, list); break; }")
        elif n in gen:
            pc.append("  if (n > 256) n = 256; real(n, made); for (int i = 0; i < n; i++) map_set(%s, %s[i], made[i]); break; }" % (gen[n], ptr[0][1]))
        elif n in ("glCreateProgram", "glCreateShader"):
            pc.append("  map_set(%s, was, real(%s)); break; }" % ("M_PRG" if n == "glCreateProgram" else "M_SHD", args))
        elif n == "glGetUniformLocation":
            pc.append("  location_set(program, (int32_t)was, real(%s)); break; }" % args)
        elif n == "glUseProgram":
            pc.append("  current_program = program; real(%s); break; }" % args)
        elif n == "glBindFramebuffer":
            pc.append("  if (!framebuffer) framebuffer = window_fbo; real(%s); break; }" % args)
        elif n == "glLinkProgram":
            pc.append("  real(%s); linked(program); break; }" % args)
        elif n == "glCompileShader":
            pc.append("  real(%s); compiled(shader); break; }" % args)
        elif n in ("glReadBuffer", "glDrawBuffer"):
            pc.append("  if (%s == GL_BACK || %s == GL_FRONT) %s = GL_COLOR_ATTACHMENT0; real(%s); break; }" % (ps[0][1], ps[0][1], ps[0][1], args))
        elif n in ("glDrawArrays", "glDrawElements", "glDrawArraysInstanced", "glDrawElementsInstanced"):
            pc.append("  real(%s); drawn(); break; }" % args)
        else:
            pc.append("  %sreal(%s); break; }" % ("(void)" if isret else "", args))
        p += pc
    r.append("static const struct { const char *name; void *fn; } k_rec[] = {")
    for n in names + HAND:
        r.append("  {\"%s\", (void *)rec_%s}," % (n, n))
    for a, n in ALIAS.items():
        r.append("  {\"%s\", (void *)rec_%s}," % (a, n))
    r.append("};")
    p.append("/* names */")
    open(argv[2], "w").write("// Made by linux/gl/gen_glrec.py. Not to be edited.\n" + "\n".join(r) + "\n")
    open(argv[3], "w").write("// Made by linux/gl/gen_glrec.py. Not to be edited.\n#ifdef GLREC_IDS\n" + p[0] + "\nstatic const char *const k_names[] = {" +
                             ", ".join('"%s"' % x[2:] for x in ids) + "};\n#else\n" + "\n".join(p[1:]) + "\n#endif\n")


main(sys.argv)
