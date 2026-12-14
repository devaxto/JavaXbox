import java.nio.file.Files;
import java.nio.file.Path;

import net.fabricmc.loader.impl.util.FileSystemUtil;
import net.fabricmc.loader.impl.util.FileSystemUtil.AccessMode;

public class OneClientRemapTest {
    public static void main(String[] args) throws Exception {
        if (Runtime.version().feature() != 25) {
            throw new IllegalStateException("OneClient requires Java 25");
        }

        // Resolve Java classes without initializing Display or loading the Xbox native on CI.
        ClassLoader loader = OneClientRemapTest.class.getClassLoader();
        Class.forName("org.lwjgl.LWJGLException", false, loader);
        Class.forName("org.lwjgl.opengl.Display", false, loader);
        Class.forName("org.lwjgl.util.glu.GLU", false, loader);

        Path client = Path.of(args[0]);
        try (var jar = FileSystemUtil.getJarFileSystem(client.toUri(), AccessMode.READ_ONLY)) {
            if (!jar.get().isReadOnly() || !Files.exists(jar.get().getPath("/net/minecraft/client/main/Main.class"))) {
                throw new IllegalStateException("Could not read the official client with Fabric's Java 25 ZipFS API");
            }
        }
    }
}
