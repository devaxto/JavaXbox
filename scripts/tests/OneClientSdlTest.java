import org.lwjgl.sdl.SDLVideo;

// Enumerate the packaged SDL backends through Pylon without creating a window.
public class OneClientSdlTest {
    public static void main(String[] args) {
        for (int i = 0; i < SDLVideo.SDL_GetNumVideoDrivers(); ++i) {
            if ("bandit".equals(SDLVideo.SDL_GetVideoDriver(i))) {
                System.out.println("Pylon found the packaged Bandit SDL3 driver");
                return;
            }
        }
        throw new AssertionError("Missing Bandit SDL3 driver");
    }
}
