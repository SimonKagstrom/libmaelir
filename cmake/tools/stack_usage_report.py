#!/usr/bin/env python3
"""List the functions with the largest stack frames, from GCC -fstack-usage .su files.

Each .su line is "file:line:column:function<TAB>bytes<TAB>qualifiers", where the
qualifiers are static, dynamic or dynamic,bounded. Third party code (FetchContent, i.e.,
in _deps/) is listed separately, so that it doesn't hide the project's own frames.
"""

import argparse
import pathlib


def is_third_party(location):
    return "/_deps/" in location.split(":", 1)[0]


def print_largest(title, frames, instantiations, count):
    largest = sorted(frames.items(), key=lambda item: item[1][0], reverse=True)

    print(f"Largest stack frames, {title} (of {len(frames)} functions):")
    for location, (size, qualifiers) in largest[:count]:
        path, line_number, _column, function = location.split(":", 3)
        if len(function) > 120:
            function = function[:117] + "..."
        instantiation_count = len(instantiations[location])
        if instantiation_count > 1:
            function += f" (x{instantiation_count})"
        print(f"  {size:6}  {qualifiers:15}  {pathlib.Path(path).name}:{line_number}  {function}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build_dir", type=pathlib.Path)
    parser.add_argument("--count", type=int, default=5)
    args = parser.parse_args()

    # Inline functions from headers show up in every object using them, so key by
    # location. Template instantiations are merged by dropping the "[with ...]" part,
    # keeping the largest frame.
    frames = {}
    instantiations = {}
    for su_file in args.build_dir.rglob("*.su"):
        for line in su_file.read_text(errors="replace").splitlines():
            parts = line.split("\t")
            if len(parts) != 3 or not parts[1].isdigit():
                continue
            location, size, qualifiers = parts
            instantiations.setdefault(location.split(" [with ")[0], set()).add(location)
            location = location.split(" [with ")[0]
            if location not in frames or int(size) > frames[location][0]:
                frames[location] = (int(size), qualifiers)

    own = {location: frame for location, frame in frames.items() if not is_third_party(location)}
    third_party = {location: frame for location, frame in frames.items() if is_third_party(location)}

    print_largest("own code", own, instantiations, args.count)
    print_largest("third party", third_party, instantiations, args.count)


if __name__ == "__main__":
    main()
