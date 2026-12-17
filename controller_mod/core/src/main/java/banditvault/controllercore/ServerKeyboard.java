package banditvault.controllercore;

import java.lang.reflect.Method;
import java.util.function.Consumer;

/** One CoreText session per focused server field, shared by the non-GLFW Java adapters. */
public final class ServerKeyboard {
    public enum Result { INACTIVE, EDITING, SUBMITTED }
    private static native int begin(String text, int limit);
    private static native String read(int[] status);
    private static native void end();

    private static boolean loaded, unavailable;
    private static Object active, dismissed;
    private static final int[] status = new int[2];
    private static int revision;

    private ServerKeyboard() {}

    public static boolean isServerScreen(Object screen) {
        if (screen == null) return false;
        String name = screen.getClass().getName();
        return name.equals("net.minecraft.class_422") || name.equals("net.minecraft.class_420")
            || name.equals("net.minecraft.client.gui.screens.EditServerScreen")
            || name.equals("net.minecraft.client.gui.screens.DirectJoinServerScreen")
            || name.equals("net.minecraft.client.gui.screen.AddServerScreen")
            || name.equals("net.minecraft.client.gui.screen.DirectConnectScreen");
    }

    public static void close() {
        if (active != null) {
            active = null;
            end();
        }
        dismissed = null;
    }

    public static void rearm() { dismissed = null; }

    public static Result edit(Object field, String text, int limit, Consumer<String> apply) {
        if (unavailable || field == dismissed) return Result.INACTIVE;
        try {
            if (field != active) {
                close();
                if (field == null) return Result.INACTIVE;
                if (!loaded) {
                    String path = System.getProperty("bandit.keyboard.library");
                    if (path == null) return Result.INACTIVE;
                    System.load(path);
                    loaded = true;
                }
                revision = begin(text, limit);
                if (revision == 0) {
                    dismissed = field;
                    return Result.INACTIVE;
                }
                active = field;
                return Result.EDITING;
            }
            String value = read(status);
            if (revision != status[0]) {
                revision = status[0];
                if (!value.equals(text)) apply.accept(value);
            }
            if ((status[1] & 3) == 0) return Result.EDITING;
            close();
            dismissed = field;
            return (status[1] & 1) != 0 ? Result.SUBMITTED : Result.INACTIVE;
        } catch (LinkageError | SecurityException ex) {
            active = null;
            unavailable = true;
            System.err.println("[Bandit] Server keyboard unavailable: " + ex.getClass().getSimpleName());
            return Result.INACTIVE;
        }
    }

    // Forge 1.20 uses SRG names, older Fabric uses intermediary and newer
    // NeoForge uses Mojang names. Only inspect the two multiplayer forms.
    private static Method method(Object obj, String names, Class<?>... args) throws NoSuchMethodException {
        for (String name : names.split(" ")) {
            try { return obj.getClass().getMethod(name, args); }
            catch (NoSuchMethodException ignored) {}
        }
        throw new NoSuchMethodException(names);
    }

    public static boolean tick(Object screen) {
        if (!isServerScreen(screen)) {
            close();
            return false;
        }
        try {
            Object field = method(screen, "getFocused m_7222_ method_25399").invoke(screen);
            if (field == null || !(field.getClass().getSimpleName().equals("EditBox")
                    || field.getClass().getName().equals("net.minecraft.class_342"))) {
                close();
                return false;
            }
            if (field == dismissed) return false;
            Method getter = method(field, "getValue m_94155_ method_1882");
            Method setter = method(field, "setValue m_94144_ method_1852", String.class);
            String value = (String)getter.invoke(field);
            return edit(field, value, 255, text -> {
                try { setter.invoke(field, text); }
                catch (ReflectiveOperationException ex) { throw new IllegalStateException(ex); }
            }) != Result.INACTIVE;
        } catch (ReflectiveOperationException | RuntimeException ex) {
            close();
            return false;
        }
    }
}
