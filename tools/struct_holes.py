#!/usr/bin/env python3
"""List structs/classes which member reordering would make smaller.

Reads the DWARF info of an ELF file (needs pyelftools, e.g., from the Zephyr venv) and
compares each type's size with its size when members are sorted by alignment.

Example:
    struct_holes.py ~/build/akelito/bangle_js/zephyr/zephyr.elf --filter /devel/akelito/ -v
"""
import argparse

from elftools.elf.elffile import ELFFile

STRIP = {"DW_TAG_typedef", "DW_TAG_const_type", "DW_TAG_volatile_type"}
RECORDS = ("DW_TAG_structure_type", "DW_TAG_class_type", "DW_TAG_union_type")

# Complete definitions by (tag, qualified name), to resolve declarations across CUs
g_definitions = {}
g_alignment = {}


def qualified_name(die):
    parts = []
    while die is not None and die.tag != "DW_TAG_compile_unit":
        name = die.attributes.get("DW_AT_name")
        if name:
            parts.append(name.value.decode())
        die = die.get_parent()
    return "::".join(reversed(parts))


def resolve(die):
    while die is not None and die.tag in STRIP:
        if "DW_AT_type" not in die.attributes:
            return None
        die = die.get_DIE_from_attribute("DW_AT_type")
    if die is not None and "DW_AT_declaration" in die.attributes:
        die = g_definitions.get((die.tag, qualified_name(die)), die)
    return die


def type_size(die):
    die = resolve(die)
    if die is None:
        return 0
    if "DW_AT_byte_size" in die.attributes:
        return die.attributes["DW_AT_byte_size"].value
    if die.tag == "DW_TAG_array_type":
        count = 1
        for child in die.iter_children():
            if child.tag != "DW_TAG_subrange_type":
                continue
            if "DW_AT_count" in child.attributes:
                count *= child.attributes["DW_AT_count"].value
            elif "DW_AT_upper_bound" in child.attributes:
                count *= child.attributes["DW_AT_upper_bound"].value + 1
            else:
                count = 0
        return count * type_size(die.get_DIE_from_attribute("DW_AT_type"))
    return 0


def type_alignment(die):
    die = resolve(die)
    if die is None:
        return 1
    if "DW_AT_alignment" in die.attributes:
        return die.attributes["DW_AT_alignment"].value
    if die.offset in g_alignment:
        return g_alignment[die.offset]

    if die.tag in RECORDS:
        alignment = 1
        for child in die.iter_children():
            if child.tag == "DW_TAG_inheritance" or (
                    child.tag == "DW_TAG_member" and "DW_AT_data_member_location" in child.attributes):
                alignment = max(alignment, type_alignment(child.get_DIE_from_attribute("DW_AT_type")))
    elif die.tag == "DW_TAG_array_type":
        alignment = type_alignment(die.get_DIE_from_attribute("DW_AT_type"))
    else:
        alignment = max(1, min(type_size(die), 8))

    g_alignment[die.offset] = alignment
    return alignment


def cu_files(dwarf, cu):
    """Return (file list, index base) for the CU's line program."""
    lp = dwarf.line_program_for_CU(cu)
    if not lp:
        return None, 0
    v5 = lp.header.version >= 5
    dirs = lp["include_directory"]
    files = []
    for entry in lp["file_entry"]:
        # Pre-v5: directory 0 is the compilation directory, not in the list
        index = entry.dir_index if v5 else entry.dir_index - 1
        directory = dirs[index].decode() if 0 <= index < len(dirs) else ""
        files.append(directory + "/" + entry.name.decode())
    return files, 0 if v5 else 1


def layout(die):
    """Return (size, sorted size, members) or None if not analysable."""
    size = die.attributes["DW_AT_byte_size"].value
    members = []
    for child in die.iter_children():
        if child.tag not in ("DW_TAG_member", "DW_TAG_inheritance"):
            continue
        if "DW_AT_data_member_location" not in child.attributes:
            continue  # static
        if "DW_AT_bit_size" in child.attributes:
            return None
        offset = child.attributes["DW_AT_data_member_location"].value
        if not isinstance(offset, int):
            return None
        member_type = child.get_DIE_from_attribute("DW_AT_type")
        name = child.attributes["DW_AT_name"].value.decode() if "DW_AT_name" in child.attributes else "<base>"
        members.append((offset, type_size(member_type), type_alignment(member_type), name))
    if not members:
        return None

    members.sort()
    alignment = max(type_alignment(die), max(m[2] for m in members))
    total = sum(m[1] for m in members)
    sorted_size = (total + alignment - 1) // alignment * alignment
    return size, sorted_size, members


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("elf", help="ELF file with DWARF info")
    parser.add_argument("--filter", default="libmaelir",
                        help="Only types declared in files with this path substring (default: libmaelir)")
    parser.add_argument("-v", "--verbose", action="store_true", help="Show member layout")
    args = parser.parse_args()

    with open(args.elf, "rb") as f:
        dwarf = ELFFile(f).get_dwarf_info()

        for cu in dwarf.iter_CUs():
            for die in cu.iter_DIEs():
                if die.tag in RECORDS + ("DW_TAG_enumeration_type",) \
                        and "DW_AT_declaration" not in die.attributes \
                        and "DW_AT_byte_size" in die.attributes and "DW_AT_name" in die.attributes:
                    g_definitions.setdefault((die.tag, qualified_name(die)), die)

        seen = {}
        for cu in dwarf.iter_CUs():
            files, base = cu_files(dwarf, cu)
            if not files:
                continue
            for die in cu.iter_DIEs():
                if die.tag not in ("DW_TAG_structure_type", "DW_TAG_class_type"):
                    continue
                if "DW_AT_declaration" in die.attributes or "DW_AT_byte_size" not in die.attributes:
                    continue
                file_attr = die.attributes.get("DW_AT_decl_file")
                if not file_attr:
                    continue
                index = file_attr.value - base
                if not 0 <= index < len(files) or args.filter not in files[index]:
                    continue
                line = die.attributes["DW_AT_decl_line"].value if "DW_AT_decl_line" in die.attributes else 0
                key = (qualified_name(die), files[index], line)
                if key not in seen:
                    seen[key] = layout(die)

    rows = [(k, v) for k, v in seen.items() if v and v[0] > v[1]]
    rows.sort(key=lambda r: r[1][1] - r[1][0])
    for (name, path, line), (size, sorted_size, members) in rows:
        print(f"{size - sorted_size:3d} B saveable  {size:4d} -> {sorted_size:4d}  {name}  "
              f"({path.split(args.filter, 1)[-1]}:{line})")
        if args.verbose:
            for offset, member_size, alignment, member in members:
                print(f"        @{offset:4d} size {member_size:4d} align {alignment}  {member}")


if __name__ == "__main__":
    main()
