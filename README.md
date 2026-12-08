# libmaelir
libmaelir is a support library for esp32 development, also targeting unittest and
qt builds. It's used by https://github.com/SimonKagstrom/maelir and
https://github.com/SimonKagstrom/radbuzz currently, but maybe others in the
future.

## Dependencies
The CMake helpers in `cmake/` run tools, found in `PATH` at build time:

* `lv_font_conv` (`npm i lv_font_conv -g`): font conversion
* Python 3 with these packages (`pip3 install jinja2 pyyaml fonttools pillow`):
  - `jinja2`: application state and state machine generation
  - `pyyaml`: application state generation
  - `fonttools`: icon fonts
  - `pillow`: images converted to source

`python3` is whichever comes first in `PATH`, e.g., an activated venv.

## Building
Only the unit tests can be built separately:

```
cmake -GNinja -B radbuzz_unittest <path-to-libmaelir>/test/unittest/
```

## Linking
To use from other project, use `add_subdirectory()` from your `CMakeLists.txt`, adding
either `ports/qt/`, `ports/esp32/` or the `test/` directories.

## Ports
A port is selected by adding its directory, which defines these alias targets:

* `os_implementation`: threads, semaphores, time and memory. Provides `os_implementation.hh`
  (see [ports/freertos/include/os_implementation.hh](ports/freertos/include/os_implementation.hh))
  and implements `semaphore.hh` and `time.hh`
* `libmaelir_target`: provides `debug_assert.hh`
* `https_client_implementation` (optional): implements `https_client.hh`

The application defines `display_properties`, e.g., `display_800x480`, when using the display
parts.

`ports/freertos` is the OS implementation for FreeRTOS platforms. These also define a
`freertos_port` alias, providing `freertos_port.hh` with the platform parts: FreeRTOS headers,
static task creation, memory allocation and `FREERTOS_PORT_ISR_ATTR`. See
[ports/esp32/freertos_port_esp32](ports/esp32/freertos_port_esp32).

`ports/zephyr` is the OS implementation for Zephyr, added after `find_package(Zephyr)` and
`link_libraries(zephyr_interface)`, which gives all targets the Zephyr compile flags. The
threads need `CONFIG_DYNAMIC_THREAD_ALLOC` and a kernel heap, and C++ `CONFIG_STD_CPP23` with
`CONFIG_REQUIRES_FULL_LIBCPP`.

`ThreadCore` is a hint, which can be ignored on single-core platforms.

## BLE and Gadgetbridge
`BleConnection` and `GadgetBridge` are pooled threads, which run on a job pool of their own, with
`BleConnection` attached first. The application provides the `hal::IBleServer` implementation,
and for `GadgetBridge`:

* `libmaelir_gadget_bridge_application_state` as a base of its application state (after
  `libmaelir_application_state`)
* `MSG::GadgetBridgeMessages` in its `MSG::AllMessages`

The libmaelir unittests use these, so applications building them need them as well.
