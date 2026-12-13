import java.nio.file.Files;
import java.nio.file.Path;
import java.util.zip.ZipFile;

import net.fabricmc.loader.impl.launch.MappingConfiguration;
import net.fabricmc.loader.impl.lib.tinyremapper.NonClassCopyMode;
import net.fabricmc.loader.impl.lib.tinyremapper.OutputConsumerPath;
import net.fabricmc.loader.impl.lib.tinyremapper.TinyRemapper;
import net.fabricmc.loader.impl.lib.tinyremapper.TinyUtils;
import net.fabricmc.loader.impl.util.FileSystemUtil;
import net.fabricmc.loader.impl.util.log.LogCategory;
import net.fabricmc.loader.impl.util.log.TinyRemapperLoggerAdapter;
import net.fabricmc.loader.impl.util.FileSystemUtil.AccessMode;

public class OneClientRemapTest {
    public static void main(String[] args) throws Exception {
        if (Runtime.version().feature() != 25) {
            throw new IllegalStateException("OneClient requires Java 25");
        }

        Path client = Path.of(args[0]);
        Path remapped = Path.of(args[1]);
        try (var jar = FileSystemUtil.getJarFileSystem(client.toUri(), AccessMode.READ_ONLY)) {
            if (!jar.get().isReadOnly() || !Files.exists(jar.get().getPath("/net/minecraft/client/main/Main.class"))) {
                throw new IllegalStateException("Could not read the official client with Fabric's Java 25 ZipFS API");
            }
        }

        var mappings = new MappingConfiguration().getMappings();
        if (!"official".equals(mappings.getSrcNamespace()) || mappings.getClasses().isEmpty()) {
            throw new IllegalStateException("Calamus official-to-intermediary mappings were not loaded");
        }
        TinyRemapper remapper = TinyRemapper.newRemapper(new TinyRemapperLoggerAdapter(LogCategory.GAME_REMAP))
                .withMappings(TinyUtils.createMappingProvider(mappings, "official", "intermediary"))
                .rebuildSourceFilenames(true)
                .build();
        try (var output = new OutputConsumerPath.Builder(remapped).assumeArchive(true).build()) {
            output.addNonClassFiles(client, NonClassCopyMode.FIX_META_INF, remapper);
            var input = remapper.createInputTag();
            remapper.readInputsAsync(input, client);
            remapper.apply(output, input);
        } finally {
            remapper.finish();
        }

        try (var jar = new ZipFile(remapped.toFile())) {
            long mappedClasses = jar.stream()
                    .filter(entry -> entry.getName().startsWith("net/minecraft/unmapped/C_"))
                    .filter(entry -> entry.getName().endsWith(".class"))
                    .count();
            if (mappedClasses < 1000) {
                throw new IllegalStateException("Expected a mapped 1.8.9 client, found " + mappedClasses + " Calamus classes");
            }
            System.out.println("OneClient 1.8.9 Calamus remap verified (" + mappedClasses + " classes)");
        }
    }
}
