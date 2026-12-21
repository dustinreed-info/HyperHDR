package info.dustinreed.ambilight;

import android.graphics.SurfaceTexture;
import android.opengl.*;
import android.os.Handler;
import android.view.Surface;
import java.nio.*;
import static android.opengl.EGL14.*;
import static android.opengl.GLES20.*;

/** Alternative consumer for devices which cannot deliver CPU-readable ImageReader surfaces.
 * Uses only the same non-secure projection. The GL readback is synchronous and can be expensive. */
final class TextureReader implements AutoCloseable {
    private final int width, height;
    private EGLDisplay display = EGL_NO_DISPLAY;
    private EGLContext context = EGL_NO_CONTEXT;
    private EGLSurface target = EGL_NO_SURFACE;
    private SurfaceTexture texture;
    private final float[] transform = new float[16];
    private int matrix;
    private final ByteBuffer pixels;
    private final FloatBuffer corners;
    Surface surface;
    String renderer;

    TextureReader(int w,int h,Handler worker,Runnable ready) {
        width=w; height=h;
        pixels=ByteBuffer.allocateDirect(w*h*4);
        corners=ByteBuffer.allocateDirect(32).order(ByteOrder.nativeOrder()).asFloatBuffer();
        corners.put(new float[]{-1,-1,1,-1,-1,1,1,1}).rewind();
        try {
            display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
            int[] tmp=new int[2];
            require(eglInitialize(display,tmp,0,tmp,1));
            int[] attrs={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,
                EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
            EGLConfig[] configs=new EGLConfig[1];
            require(eglChooseConfig(display,attrs,0,configs,0,1,tmp,0) && tmp[0]>0);
            context=eglCreateContext(display,configs[0],EGL_NO_CONTEXT,new int[]{EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE},0);
            target=eglCreatePbufferSurface(display,configs[0],new int[]{EGL_WIDTH,w,EGL_HEIGHT,h,EGL_NONE},0);
            require(eglMakeCurrent(display,target,target,context));
            renderer=glGetString(GL_RENDERER);
            int program=glCreateProgram();
            // glReadPixels starts at the bottom. Reverse V before the producer's crop/rotation transform.
            glAttachShader(program,shader(GL_VERTEX_SHADER,
                "attribute vec2 pos; uniform mat4 mat; varying vec2 uv; void main(){"+
                "gl_Position=vec4(pos,0.,1.); uv=(mat*vec4(pos.x*.5+.5,.5-pos.y*.5,0.,1.)).xy;}"));
            glAttachShader(program,shader(GL_FRAGMENT_SHADER,
                "#extension GL_OES_EGL_image_external : require\nprecision mediump float;"+
                "uniform samplerExternalOES tex; varying vec2 uv; void main(){gl_FragColor=texture2D(tex,uv);}"));
            glBindAttribLocation(program,0,"pos");
            glLinkProgram(program);
            glGetProgramiv(program,GL_LINK_STATUS,tmp,0); require(tmp[0]!=0);
            glUseProgram(program);
            matrix=glGetUniformLocation(program,"mat");
            glEnableVertexAttribArray(0);
            glVertexAttribPointer(0,2,GL_FLOAT,false,0,corners);
            glViewport(0,0,w,h);
            glDisable(GL_DITHER);
            glGenTextures(1,tmp,0);
            int external=GLES11Ext.GL_TEXTURE_EXTERNAL_OES;
            glBindTexture(external,tmp[0]);
            glTexParameteri(external,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(external,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(external,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(external,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            texture=new SurfaceTexture(tmp[0]);
            texture.setDefaultBufferSize(w,h);
            texture.setOnFrameAvailableListener(t -> { if (t==texture) ready.run(); },worker);
            surface=new Surface(texture);
        } catch (RuntimeException e) { close(); throw e; }
    }

    private static void require(boolean ok) {
        if (!ok) throw new IllegalStateException("EGL consumer unavailable");
    }

    private static int shader(int type,String text) {
        int id=glCreateShader(type);
        glShaderSource(id,text); glCompileShader(id);
        int[] ok=new int[1]; glGetShaderiv(id,GL_COMPILE_STATUS,ok,0);
        require(ok[0]!=0);
        return id;
    }

    private long timestamp=Long.MIN_VALUE;
    boolean acquire() {
        texture.updateTexImage();
        long stamp=texture.getTimestamp();
        if (stamp==timestamp) return false;
        timestamp=stamp;
        return true;
    }

    ByteBuffer read() {
        texture.getTransformMatrix(transform);
        glUniformMatrix4fv(matrix,1,false,transform,0);
        glDrawArrays(GL_TRIANGLE_STRIP,0,4);
        pixels.clear();
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        require(glGetError()==GL_NO_ERROR);
        return pixels;
    }

    @Override public void close() {
        if (surface!=null) surface.release();
        if (texture!=null) { texture.setOnFrameAvailableListener(null); texture.release(); texture=null; }
        if (display!=EGL_NO_DISPLAY) {
            eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
            if (target!=EGL_NO_SURFACE) eglDestroySurface(display,target);
            if (context!=EGL_NO_CONTEXT) eglDestroyContext(display,context);
            eglTerminate(display);
            eglReleaseThread();
        }
    }
}
