#!/usr/bin/env python3

import jinja2
import yaml
import sys
import os

type_size_mapping = {
    "bool" : 1,
    "enum" : 1,
    "uint8_t": 1,
    "uint16_t": 2,
    "uint32_t": 4,
    "int8_t": 1,
    "int16_t": 2,
    "int32_t": 4,
    "float" : 4,
    "milliseconds" : 4,
    "seconds" : 4,
}


def is_number(value):
    try:
        float(value)
        return True
    except ValueError:
        pass

    # float() doesn't accept hex, e.g., 0x1f
    if value.startswith("0x"):
        try:
            int(value, 16)
            return True
        except ValueError:
            pass

    return False


def fail(message):
    print(message)
    sys.exit(1)


def fnv1a_hash(text):
    "32-bit FNV-1a, as Fnv1aHash() in fnv1a_hash.hh"
    value = 2166136261

    for byte in text.encode("utf-8"):
        value ^= byte
        value = (value * 16777619) & 0xFFFFFFFF

    return value


def is_group(node):
    "Groups have named parameters or groups, while parameters have a type"
    return (
        isinstance(node, dict)
        and len(node) > 0
        and not isinstance(node.get("type"), str)
    )


def check_name(name, prefix):
    "Fail if a parameter or group name can't be used"
    # Generated in the parameters and groups
    if name == "parameters" or (not prefix and name == "persistent_parameters"):
        fail(f"Reserved name: {prefix}{name}")
    # Not allowed in C++
    if prefix and name == prefix.split("::")[-2]:
        fail(f"Same name as its group: {prefix}{name}")


def set_group_setting(group_settings, setting, group, value):
    "The same group can be in several files, but must have the same setting in all"
    if group_settings[setting].setdefault(group, value) != value:
        fail(f"Both {setting} and not: {group}")


def flatten_parameters(node, group_settings, prefix=""):
    """
    Yield the (qualified C++ name, definition) of all parameters, also in groups. A group's
    "persistent: true/false" and "in_place: true/false" are put in group_settings, by the
    setting and the group's name
    """
    for name, value in node.items():
        # The group's own, while a parameter with that name is a mapping
        if prefix and name in group_settings and isinstance(value, bool):
            set_group_setting(group_settings, name, prefix[: -len("::")], value)
            continue
        check_name(name, prefix)

        if is_group(value):
            yield from flatten_parameters(value, group_settings, f"{prefix}{name}::")
        else:
            yield f"{prefix}{name}", value


def flatten_default_values(node, parameters, prefix=""):
    "Yield the (qualified C++ name, default value) of all parameters, also in groups"
    for name, value in node.items():
        qualified = f"{prefix}{name}"

        # Default values can be mappings ({}), so only the parameters tell what the groups are
        if qualified in parameters:
            yield qualified, value
        elif isinstance(value, dict) and any(
            parameter.startswith(f"{qualified}::") for parameter in parameters
        ):
            yield from flatten_default_values(value, parameters, f"{qualified}::")
        else:
            fail(f"Unknown parameter in application_state: {qualified}")


class Group:
    "Parameters and groups, by name"

    def __init__(self):
        self.parameters = {}
        self.groups = {}

    def __dict__(self):
        return {
            "parameters": [param.__dict__() for param in self.parameters.values()],
            "groups": {name: group.__dict__() for name, group in self.groups.items()},
            "all_parameters": self.all_parameters(),
        }

    def all_parameters(self):
        "The parameters of the group and its subgroups, relative to the group"
        out = [param.leaf for param in self.parameters.values() if not param.is_orphan]
        for name, group in self.groups.items():
            out += [f"{name}::{param}" for param in group.all_parameters()]

        return out


def create_groups(parameters):
    "Create the root group, with all parameters"
    root = Group()

    for param in parameters.values():
        group = root
        for name in param.name.split("::")[:-1]:
            if name in group.parameters:
                fail(f"{name} is both a parameter and a group, for {param.name}")
            group = group.groups.setdefault(name, Group())

        if param.leaf in group.groups:
            fail(f"{param.name} is both a parameter and a group")
        group.parameters[param.leaf] = param

    return root


class Parameter:
    "A parameter"

    def __init__(self, name, type, persistent=None, in_place=None):
        # With the groups, e.g., configuration::max_watts
        self.name = name
        # Without the groups
        self.leaf = name.split("::")[-1]
        # As a C++ identifier
        self.id = name.replace("::", "__")
        self.is_orphan = False
        # From a state which isn't in this application, i.e., normally an orphan
        self.declaration_only = False
        self.type = type
        self.return_type = ""
        self.is_atomic = type in type_size_mapping.keys()
        # Stored in the NVM, by the hash of the name. None if inherited from the groups
        self.persistent = persistent
        # A single instance, used with a mutex locked. None if inherited from the groups
        self.in_place = in_place
        self.name_hash = fnv1a_hash(name)

        if self.type.startswith("enum"):
            self.is_atomic = True

        if self.type.startswith("struct"):
            self.type = self.type[len("struct") :].strip()
            self.return_type = self.type
        elif self.type.startswith("std::optional<"):
            self.return_type = self.type

    def storage_type(self):
        "How the value is held in the application state (also the type of an orphan's storage)"
        if self.in_place:
            return f"in_place<{self.type}>"
        if not self.is_atomic:
            return f"os::shared_ptr<{self.type}>"
        return f"std::atomic<{self.type}>"

    def __dict__(self):
        return {
            "name": self.name,
            "leaf": self.leaf,
            "id": self.id,
            "type": self.type,
            "storage_type": self.storage_type(),
            "return_type": self.return_type,
            "is_atomic": self.is_atomic,
            "is_orphan": self.is_orphan,
            "persistent": self.persistent,
            "in_place": self.in_place,
            "name_hash": f"0x{self.name_hash:08x}",
        }


def resolve_setting(parameters, setting, by_group):
    "Parameters without their own setting get the one of the closest group which has it"
    for param in parameters.values():
        if getattr(param, setting) is not None:
            continue

        groups = param.name.split("::")[:-1]
        value = False
        while groups:
            group = "::".join(groups)
            if group in by_group:
                value = by_group[group]
                break
            groups.pop()

        setattr(param, setting, value)


def check_persistent(parameters):
    "Persistent parameters must be storable by INvm and in the application state, with unique keys"
    keys = {}

    for param in parameters.values():
        if not param.persistent:
            continue
        # Structs and optionals must be trivially copyable, which INvm checks
        if not (param.is_atomic or param.type == "std::string" or param.return_type):
            fail(f"{param.name} is persistent, but {param.type} can't be stored")
        # Not stored if it's from a state which isn't in the application
        if param.is_orphan and not param.declaration_only:
            fail(f"{param.name} is persistent, but not in the application state")
        if param.name_hash in keys:
            fail(f"{param.name} and {keys[param.name_hash]} have the same name hash")

        keys[param.name_hash] = param.name


def check_in_place(parameters):
    "In-place parameters can't be read or written as a whole, which atomics and INvm need"
    for param in parameters.values():
        if not param.in_place:
            continue
        if param.is_atomic:
            fail(f"{param.name} is in_place, but {param.type} is atomic")
        if param.persistent:
            fail(f"{param.name} is both in_place and persistent")


class ApplicationStateParameter:
    "A parameter in the application state"

    def __init__(self, name, parameter, default_value):
        self.index = -1
        self.name = name
        self.parameter = parameter
        self.default_value = default_value

        if not isinstance(self.default_value, list):
            self.default_value = [self.default_value]

        for i, v in enumerate(self.default_value):
            if isinstance(v, bool):
                v = "true" if v else "false"

            if not self.parameter.is_atomic and isinstance(v, str):
                escape = '"' if not is_number(v) else ""
                v = f"{escape}{v}{escape}"
            self.default_value[i] = v

        if parameter.type == "std::string" and not isinstance(default_value, str):
            raise ValueError(f"Default value for {name} must be a string")

    def set_index(self, index):
        self.index = index

    def __dict__(self):
        return {
            "index": self.index,
            "name": self.name,
            "parameter": self.parameter.__dict__(),
            "default_value": self.default_value,
        }


def generate_output(
    template_directory,
    output_directory,
    parameters,
    application_state_parameters,
    orphans,
    cpp_includes,
):
    assert (
        len(application_state_parameters) > 0
    ), "No application state parameters defined"

    context = {
        "parameters": [param.__dict__() for param in parameters.values()],
        "root": create_groups(parameters).__dict__(),
        "orphans": [param.__dict__() for param in orphans],
        "application_state_parameters": [
            asp.__dict__() for asp in application_state_parameters
        ],
        "max_index": max(asp.index for asp in application_state_parameters),
    }

    template_loader = jinja2.FileSystemLoader(searchpath=template_directory)
    template_env = jinja2.Environment(loader=template_loader)

    hh_template = template_env.get_template("generated_application_state.hh.jinja2")
    hh_output = hh_template.render(
        parameters=context["parameters"],
        root=context["root"],
        application_state_parameters=context["application_state_parameters"],
        max_index=context["max_index"],
        orphans=context["orphans"],
        cpp_includes=cpp_includes,
    )
    with open(
        os.path.join(output_directory, "generated_application_state.hh"), "w"
    ) as f:
        f.write(hh_output)

    cc_template = template_env.get_template("generated_application_state.cc.jinja2")
    cc_output = cc_template.render(
        parameters=context["parameters"],
        application_state_parameters=context["application_state_parameters"],
        orphans=context["orphans"],
    )
    with open(
        os.path.join(output_directory, "generated_application_state.cc"), "w"
    ) as f:
        f.write(cc_output)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print(
            "Usage: generate_application_state.py <output_directory> <input_yaml> [input_yaml ...] "
            "[--declarations-only <input_yaml> ...]"
        )
        sys.exit(1)

    template_directory = os.path.join(
        os.path.dirname(os.path.abspath(__file__)), "..", "templates"
    )
    output_directory = sys.argv[1]
    args = sys.argv[2:]
    # Of the states which aren't in the application, i.e., only their parameters (as orphans)
    declaration_files = []
    if "--declarations-only" in args:
        split = args.index("--declarations-only")
        declaration_files = args[split + 1 :]
        args = args[:split]

    # Each file once, e.g., if several states have the same base
    input_files = {}
    for f in args:
        input_files.setdefault(os.path.realpath(f), False)
    for f in declaration_files:
        input_files.setdefault(os.path.realpath(f), True)

    os.makedirs(output_directory, exist_ok=True)

    parameters = {}
    # Where each parameter was declared, for the error if declared again
    declared_in = {}
    # For all of the group, also when it's extended in other files
    group_settings = {"persistent": {}, "in_place": {}}
    cpp_includes = []
    application_state_raw = []

    for input_file, declaration_only in input_files.items():
        with open(input_file, "r") as f:
            data = yaml.safe_load(f)

        if "parameters" in data:
            if not isinstance(data["parameters"], dict):
                print(f"Invalid parameters setup in {input_file}: expected mapping")
                sys.exit(1)

            for name, param in flatten_parameters(data["parameters"], group_settings):
                if not isinstance(param, dict) or "type" not in param:
                    print(f"Invalid parameter setup in {input_file}: {name}")
                    sys.exit(1)
                for setting in group_settings:
                    if not isinstance(param.get(setting, False), bool):
                        fail(f"Invalid {setting} in {input_file}: {name}")
                if name in declared_in:
                    fail(f"{name} is declared in both {declared_in[name]} and {input_file}")
                declared_in[name] = input_file
                parameters[name] = Parameter(
                    name, param["type"], param.get("persistent"), param.get("in_place")
                )
                parameters[name].declaration_only = declaration_only

        if "cpp_includes" in data:
            for include in data["cpp_includes"]:
                cpp_includes.append(include)

        if "application_state" in data and not declaration_only:
            if not isinstance(data["application_state"], dict):
                print(
                    f"Invalid application_state setup in {input_file}: expected mapping"
                )
                sys.exit(1)

            application_state_raw.append(data["application_state"])

    # Resolve the application state. A later default value (e.g., from the application's own
    # files, which come last) replaces an earlier one
    application_state_by_name = {}
    for default_values in application_state_raw:
        for name, default_value in flatten_default_values(default_values, parameters):
            application_state_by_name[name] = ApplicationStateParameter(
                name, parameters[name], default_value
            )
    application_state = list(application_state_by_name.values())

    orphans = [
        param
        for param in parameters.values()
        if param.name not in application_state_by_name
    ]
    for param in orphans:
        param.is_orphan = True

    for setting, by_group in group_settings.items():
        resolve_setting(parameters, setting, by_group)
    check_persistent(parameters)
    check_in_place(parameters)

    # Sort the application state by alignment (largest first)
    application_state.sort(
        key=lambda asp: (
            type_size_mapping[asp.parameter.type.split(' ', 1)[0]]
            if asp.parameter.type.split(' ', 1)[0] in type_size_mapping
            # Variable/unknown size parameters are placed at the end
            else 32
        ),
        reverse=True,
    )

    for i, asp in enumerate(application_state):
        asp.set_index(i)

    generate_output(
        template_directory,
        output_directory,
        parameters,
        application_state,
        orphans,
        cpp_includes,
    )
