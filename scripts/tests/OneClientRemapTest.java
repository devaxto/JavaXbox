import java.nio.file.Files;
import java.nio.file.Path;

import net.fabricmc.loader.impl.util.FileSystemUtil;
import net.fabricmc.loader.impl.util.FileSystemUtil.AccessMode;

public class OneClientRemapTest {
    public static void main(String[] args) throws Exception {
        if (Runtime.version().feature() != 25) {
            throw new IllegalStateException("OneClient requires Java 25");
        }

        Path client = Path.of(args[0]);
        try (var jar = FileSystemUtil.getJarFileSystem(client.toUri(), AccessMode.READ_ONLY)) {
            if (!jar.get().isReadOnly() || !Files.exists(jar.get().getPath("/net/minecraft/client/main/Main.class"))) {
                throw new IllegalStateException("Could not read the official client with Fabric's Java 25 ZipFS API");
            }
        }
    }
}
