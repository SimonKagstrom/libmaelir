# Application state

The state shared between threads, generated from YAML files. The access is in
[application_state.hh](include/application_state.hh), and the generation in
[generate_application_state.cmake](../../cmake/generate_application_state.cmake).

## Composition

An application state can be composed from one or more bases, e.g.,

```cmake
generate_application_state(my_state BASE common_application_state FILES parameters.yml application_state.yml)
```

Parts of the state can also come with the modules which use them, by linking:

```cmake
target_link_libraries(gadget_bridge PRIVATE bluetooth_application_state gadget_bridge_application_state)
```

libmaelir has these, in [application_state/](../../application_state):

| State | Parameters |
|-------|------------|
| `common_application_state` | `software_version`, `demo_mode`, `standby_mode`, `clock`, `uptime`, `timezone` |
| `battery_application_state` | `battery::*` |
| `bluetooth_application_state` | `bluetooth::*` |
| `brightness_application_state` | `configuration::brightness_mode` |
| `gadget_bridge_application_state` | `navigation::*`, `call_ongoing`, `weather`, `calendar` |
| `gps_application_state` | `gps::*`, `position` |
| `ota_application_state` | `ota::*` |
| `wifi_application_state` | `wifi::*` |

For this, the program(s) using the state must be registered:

```cmake
application_state_programs(my_state my_program)
```

At the end of the configuration, the link graphs of the state and its programs are walked, and
the files of all declared states found are included. Dependencies come before the libraries
linking them, and the own files of the generated state come last. A parameter must be declared
in one file only, but a later default value overrides an earlier one, e.g., to set
project-specific defaults.

The parameters of the other declared states are still declared, as [orphans](#orphans), so that
code using them if present builds. They can then also be persistent (e.g., via their group),
but aren't stored.

Relative paths are from the calling directory. All declared states are linked to the generated
state, so their usage requirements (include directories etc) come along. They can be defined
before or after, since their files are only looked up at the end.

## Groups

Parameters can be grouped (also in several levels) in the YAML files, e.g.,

```yaml
parameters:                  application_state:
  configuration:               configuration:
    max_watts:                   max_watts: 1000
      type: uint16_t
```

which is accessed as `AS::configuration::max_watts`. Parameters are independent of others in the
group, but `AS::configuration` can be used in lists of parameters instead of listing all of them.

## Persistent parameters

Parameters to store in the NVM are marked with `persistent: true`, either on the parameter or on a
group:

```yaml
parameters:
  configuration:
    persistent: true
    max_watts:
      type: uint16_t
    home_position:
      type: struct HomePosition
      persistent: false
```

A group's setting is for all of the group (also its subgroups, and where the group is extended in
other files), and the closest one wins. Persistent parameters get a `kNameHash`, the `Fnv1aHash()`
of the name (e.g., `"configuration::max_watts"`), and are listed in `AS::persistent_parameters`.
They must be in the application state, and of a type `INvm` can store (also trivially copyable
structs), or a `std::optional` of one, which is erased from the NVM when empty. The keys must be
unique.

## In-place parameters

Large parameters, which should neither be copied nor allocated when changed, are marked with
`in_place: true`:

```yaml
parameters:
  track:
    type: struct Track
    in_place: true
```

There's a single instance of these, which is used with a mutex locked, via
`ApplicationState::LockWritable()` and `LockReadable()`. The type doesn't have to be copyable or
comparable. They can't be persistent, or of a simple (atomic) type.

It can also be set on a group, as for persistent, where simple types need `in_place: false`. Each
parameter in the group still has its own mutex, so use a struct for values which should be locked
together.

## Orphans

A parameter without a default value (in `application_state`) is an orphan: it's declared, but not
in the state. E.g., the parameters of a state which the application doesn't link. Code which uses
a parameter if the application has it is guarded with `IsPresent()`:

```cpp
if constexpr (AS::gps::utc::IsPresent())
{
    SetTime(m_state.Get<AS::gps::utc>());
}
```

The discarded branch still has to compile, so an orphan has the type it would have in the state.
It isn't defined, though, so accessing it outside such a branch fails to link (or to compile, for
writes). Orphans are left out of lists of parameters, so a cache (or listener, writer etc) can list
them, and the guarded code use them:

```cpp
// Only AS::standby_mode if AS::gps::utc is an orphan
ApplicationState::PartialReadOnlyCache<AS::gps::utc, AS::standby_mode> m_state_cache;

const auto& changes = m_state_cache.Pull();
if constexpr (AS::gps::utc::IsPresent())
{
    changes.OnNewValue<AS::gps::utc>([this](auto utc) { SetTime(utc); });
}
```

A listener of only orphans isn't attached, and returns an empty cookie. An in-place orphan still
can't be in the lists, as when present.
