import org.lwjgl.Sys;

// Exercise System.load and JNI version negotiation without opening a CoreWindow.
public final class OneClientNativeTest {
    public static void main(String[] args) {
        Sys.initialize();
        if (!Sys.is64Bit()) throw new AssertionError("Expected the x64 LWJGL2 shim");
        System.out.println("OneClient LWJGL2 JNI ready: " + Sys.getVersion());
    }
}
