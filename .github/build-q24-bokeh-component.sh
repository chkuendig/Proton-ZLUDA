#!/usr/bin/env bash
set -euo pipefail

git config --global --add safe.directory '*'
test "$(git -C "$PROTON_TREE" rev-parse HEAD)" = "$GITHUB_SHA"
export CCACHE_DISABLE=1

cat > /work/build/component.mk <<'MAKE'
include $(SRCDIR)/Makefile.in

.PHONY: bokeh-wine bokeh-dxvk
bokeh-wine: $(OBJ)/.wine-x86_64-tools
	+cd "$(WINE_x86_64_OBJ)" && env $(WINE_x86_64_ENV) $(MAKE) \
	  dlls/win32u/win32u.so dlls/winevulkan/winevulkan.so dlls/winex11.drv/winex11.so \
	  dlls/winevulkan/i386-windows/winevulkan.dll dlls/winevulkan/x86_64-windows/winevulkan.dll \
	  dlls/vulkan-1/i386-windows/vulkan-1.dll dlls/vulkan-1/x86_64-windows/vulkan-1.dll

bokeh-dxvk: $(OBJ)/.dxvk-i386-configure
	+env $(DXVK_i386_ENV) ninja -j3 -C "$(DXVK_i386_OBJ)" install
MAKE

args=(-f /work/build/component.mk SRCDIR="$PROTON_TREE" CONTAINER=1
      BUILD_NAME=Proton-ZLUDA INTERNAL_TOOL_NAME=Proton-ZLUDA
      SOURCE_DATE_EPOCH=1791559305 BASE_SOURCE_DATE_EPOCH=1791559305 -j3)
out=/work/output

case "$COMPONENT" in
  wine)
    make "${args[@]}" WINE_DEPENDS= WINE_x86_64_DEPENDS= /work/build/.wine-wine-requests bokeh-wine
    grep -F 'win32u_vkGetMemoryFdKHR' /work/build/src-wine/dlls/win32u/vulkan.c
    grep -F 'vkGetMemoryFdKHR' /work/build/src-wine/dlls/winevulkan/vulkan_thunks.c
    obj=/work/build/obj-wine-x86_64/dlls
    for module in win32u winevulkan winex11.drv; do
      install -D "$obj/$module/${module%.drv}.so" "$out/files/lib/wine/x86_64-unix/${module%.drv}.so"
    done
    for arch in i386-windows x86_64-windows; do
      for module in winevulkan vulkan-1; do
        install -Dm644 "$obj/$module/$arch/$module.dll" "$out/files/lib/wine/$arch/$module.dll"
      done
    done
    ;;
  dxvk)
    make "${args[@]}" bokeh-dxvk
    obj=/work/build/dst-dxvk-i386/lib/wine/dxvk/i386-windows
    for module in d3d11 dxgi; do
      install -Dm644 "$obj/$module.dll" "$out/files/lib/wine/dxvk/i386-windows/$module.dll"
    done
    ;;
  *) exit 2 ;;
esac

(
  cd "$out"
  find files -type f -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS
  sha256sum -c SHA256SUMS
  find files -type f -print0 | sort -z | xargs -0 file > FORMATS.txt
)
{
  printf 'controller=%s\ncomponent=%s\nsource=%s\n' "$GITHUB_SHA" "$COMPONENT" \
    "$(git -C "$PROTON_TREE/$COMPONENT" rev-parse HEAD)"
  (cd "$PROTON_TREE" && sha256sum patches/"$COMPONENT"/*q*-bokeh-*.patch)
} > "$out/BUILD-IDENTITY.txt"
