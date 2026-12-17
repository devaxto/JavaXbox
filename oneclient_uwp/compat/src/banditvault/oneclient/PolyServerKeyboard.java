package banditvault.oneclient;

import banditvault.controllercore.ServerKeyboard;
import java.lang.reflect.Method;

/** Compose creates the form. Only the game thread may call CoreText. */
public final class PolyServerKeyboard {
    private static volatile Object requested;
    private static Object form, field;

    public static void open(Object next) { requested = next; }

    private static Method method(Class<?> type, String name, Class<?>... args) throws ReflectiveOperationException {
        Method m = type.getDeclaredMethod(name, args);
        m.setAccessible(true);
        return m;
    }

    public static void tick() {
        Object next = requested;
        if (form != next) {
            if (form != null) ServerKeyboard.close();
            form = field = next;
        }
        if (field == null) return;
        try {
            Class<?> type = form.getClass();
            if ((boolean)method(type, "getFinished").invoke(form)) {
                ServerKeyboard.close();
                field = null;
                return;
            }
            boolean name = field == form;
            String key = name ? "Name" : "Address";
            Object value = method(type, "get" + key).invoke(form);
            String current = (String)value.getClass().getMethod("getText").invoke(value);
            Class<?> dialog = Class.forName(type.getPackageName() + ".ServerEditDialogKt", false, type.getClassLoader());
            Method create = method(dialog, "fieldValue", String.class);
            Method set = method(type, "set" + key, value.getClass());
            var result = ServerKeyboard.edit(field, current, name ? 32 : 128, text -> {
                try { set.invoke(form, create.invoke(null, text)); }
                catch (ReflectiveOperationException e) { throw new IllegalStateException(e); }
            });
            if (result != ServerKeyboard.Result.EDITING)
                field = name && result == ServerKeyboard.Result.SUBMITTED ? new Object() : null;
        } catch (ReflectiveOperationException | RuntimeException e) {
            ServerKeyboard.close();
            field = null;
            System.err.println("[Bandit] PolyPlus keyboard unavailable: " + e.getClass().getSimpleName());
        }
    }
}
