package banditvault.oneclient.mixin;

import banditvault.oneclient.OneClientUwp;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Coerce;
import org.spongepowered.asm.mixin.injection.Redirect;

@Pseudo
@Mixin(targets = "pl.tomgirl.pylon.window.DisplaySdl", remap = false)
abstract class PylonSdlMixin {
    @Inject(method = "initSdlVideo()V", at = @At("HEAD"))
    private void banditVideo(CallbackInfo ci) {
        OneClientUwp.stage("SDL video");
    }

    @Inject(method = "create(Lpl/tomgirl/pylon/window/GpuSurface;)V",
            at = @At(value = "INVOKE", target = "Lpl/tomgirl/pylon/window/GpuSurface;createWindow(Ljava/lang/String;IIZ)J"))
    private void banditWindow(CallbackInfo ci) {
        OneClientUwp.stage("GL window");
    }

    @Inject(method = "create(Lpl/tomgirl/pylon/window/GpuSurface;)V", at = @At("RETURN"))
    private void banditDisplay(CallbackInfo ci) {
        OneClientUwp.stage("Display ready");
    }

    // Bandit sets SDL hints before starting Java. Replacing the allocator now
    // would free pre-existing SDL allocations through Java callbacks.
    @Redirect(method = "initSdlVideo()V", at = @At(value = "INVOKE",
            target = "Lorg/lwjgl/sdl/SDLStdinc;SDL_SetMemoryFunctions(Lorg/lwjgl/sdl/SDL_malloc_funcI;Lorg/lwjgl/sdl/SDL_calloc_funcI;Lorg/lwjgl/sdl/SDL_realloc_funcI;Lorg/lwjgl/sdl/SDL_free_funcI;)Z"))
    private boolean banditKeepNativeAllocator(@Coerce Object malloc, @Coerce Object calloc,
            @Coerce Object realloc, @Coerce Object free) {
        System.out.println("[Bandit] Pylon initializing SDL video with the existing UWP allocator");
        return false;
    }
}
