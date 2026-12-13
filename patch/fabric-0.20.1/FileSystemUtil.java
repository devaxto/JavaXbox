/*
 * Copyright 2016 FabricMC
 * Based on Fabric Loader 0.20.1. Licensed under the Apache License, Version 2.0
 * (https://www.apache.org/licenses/LICENSE-2.0).
 *
 * The Path overload opens ZipFS without resolving a Windows handle path.
 */
package net.fabricmc.loader.impl.util;

import java.io.IOException;
import java.net.URI;
import java.nio.file.FileSystem;
import java.nio.file.FileSystems;
import java.nio.file.Path;
import java.util.Map;
import java.util.zip.ZipError;

public final class FileSystemUtil {
    private FileSystemUtil() {
    }

    public enum AccessMode {
        READ_ONLY(Map.of("accessMode", "readOnly")),
        READ_WRITE(Map.of()),
        READ_WRITE_CREATE(Map.of("create", "true"));

        final Map<String, String> fsArgs;

        AccessMode(Map<String, String> fsArgs) {
            this.fsArgs = fsArgs;
        }
    }

    public static FileSystemDelegate getJarFileSystem(Path path, AccessMode accessMode) throws IOException {
        try {
            return new FileSystemDelegate(FileSystems.newFileSystem(path, accessMode.fsArgs), true);
        } catch (IOException | ZipError e) {
            throw new IOException("Error accessing " + path + ": " + e, e);
        }
    }

    public static FileSystemDelegate getJarFileSystem(URI uri, AccessMode accessMode) throws IOException {
        try {
            if ("jar".equalsIgnoreCase(uri.getScheme())) {
                String archive = uri.getRawSchemeSpecificPart();
                int separator = archive.indexOf("!/");
                uri = URI.create(separator < 0 ? archive : archive.substring(0, separator));
            }
            return getJarFileSystem(Path.of(uri), accessMode);
        } catch (IllegalArgumentException e) {
            throw new IOException("Error accessing " + uri + ": " + e, e);
        }
    }

    public static class FileSystemDelegate implements AutoCloseable {
        private final FileSystem fileSystem;
        private final boolean owner;

        public FileSystemDelegate(FileSystem fileSystem, boolean owner) {
            this.fileSystem = fileSystem;
            this.owner = owner;
        }

        public FileSystem get() {
            return fileSystem;
        }

        @Override
        public void close() throws IOException {
            if (owner) {
                fileSystem.close();
            }
        }
    }
}
