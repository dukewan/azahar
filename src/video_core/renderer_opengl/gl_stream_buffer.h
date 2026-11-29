// Copyright 2022 Citra Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <vector>

#include <tuple>
#include "video_core/renderer_opengl/gl_resource_manager.h"

namespace OpenGL {

class Driver;

class OGLStreamBuffer : private NonCopyable {
public:
    explicit OGLStreamBuffer(Driver& driver, GLenum target, GLsizeiptr size,
                             bool prefer_coherent = false);
    ~OGLStreamBuffer();

    GLuint GetHandle() const;
    GLsizeiptr GetSize() const;

    /*
     * Allocates a linear chunk of memory in the GPU buffer with at least "size" bytes
     * and the optional alignment requirement.
     * If the buffer is full, the whole buffer is reallocated which invalidates old chunks.
     * The return values are the pointer to the new chunk, the offset within the buffer,
     * and the invalidation flag for previous chunks.
     * The actual used size must be specified on unmapping the chunk.
     */
    std::tuple<u8*, GLintptr, bool> Map(GLsizeiptr size, GLintptr alignment = 0);

    void Unmap(GLsizeiptr size);

private:
    OGLBuffer gl_buffer;
    GLenum gl_target;

    bool coherent = false;
    bool persistent = false;

    GLintptr buffer_pos = 0;
    GLsizeiptr buffer_size = 0;
    GLintptr mapped_offset = 0;
    GLsizeiptr mapped_size = 0;
    u8* mapped_ptr = nullptr;
    // Where a Map goes when the driver's glMapBufferRange gives back null (seen on Android
    // drivers): the bytes are uploaded with glBufferSubData at Unmap instead of the draw writing
    // through a null pointer (游典: a member's Y700, 宝可梦 究极之日, SIGSEGV in SetupVertexArray).
    std::vector<u8> fallback;
    bool using_fallback = false;
};

} // namespace OpenGL
