"""Compile FC4 shopping and HUD database edits into TTFCB1 rows."""

import itertools
import re


# The native encoder reuses the original database's name dictionary. Do not
# treat unknown installer directives as new database attributes.
FIELDS = {
    "generic": {"dislibitemid", "shpcatcategory", "shpscatasubcategory1", "shpscatbsubcategory2",
                "shpitpeitemtype", "ixponloot", "ikarmaonloot", "unlockonmissioncomplete"},
    "shoptypedatas": set(),
    "shoptypedata": {"shptypshoptype", "buyvalue", "sellvalue", "bmodulatecostofitemwithkarmalevel",
                     "arkkarmalevelpricescurve"},
    "defaultpositiononscreen": {"vectordisplaydefaultposition", "displaydefaultangles",
                                "vectordisplaydefaultpositionwithsilencer", "displaydefaultangleswithsilencer"},
    "weapons": {"arkweapon"},
    "attachmentsinfo": set(),
    "attachments": set(),
    "attachmentinfo": {"arkattachmentarchetype", "suiiconname", "fattchamentposx", "fattchamentposy"},
}


def name_id(name):
    # Internal case-insensitive FNV-1a IDs, not hashes stored in the database.
    value = 2166136261
    for byte in name.lower().encode("ascii"):
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return f"{value:08X}"


def attributes(node):
    attrs = {key.lower(): value for key, value in node.attrib.items()}
    # Attachments Unlock contains a stray backslash after a ShopTypeData.
    if (len(attrs) != len(node.attrib) or (node.text or "").strip()
            or any((child.tail or "").strip() not in ("", "\\") for child in node)):
        raise ValueError(f"invalid NDB element: {node.tag}")
    return attrs


def write_recipe(replace, output, relative):
    attrs = attributes(replace)
    if replace.tag.lower() != "replace" or attrs.keys() != {"requiredfile"}:
        raise ValueError("invalid NDB replacement")
    target = relative(attrs["requiredfile"].strip()).lower()
    hud = "generated/databases/generic/hudproperties_default.ndb"
    if target not in (hud, "generated/databases/generic/shoppingitems.ndb"):
        raise ValueError(f"unsupported NDB: {target}")
    ids = itertools.count(1)
    operations = 0

    def emit(path, operation, data=""):
        nonlocal operations
        operations += 1
        output.write(f"{target}\t{'/'.join(path)}\t{operation}\t{data}\n")

    def visit(node, parent, inserting=False):
        fields = attributes(node)
        add = fields.pop("addnode", "0")
        clear = fields.pop("clearnodebeforeinsert", "0")
        index = fields.pop("count", None)
        keys = [key for key in fields if key.startswith("primarykey_")]
        allowed = FIELDS.get(node.tag.lower())
        if allowed is None or any(key.removeprefix("primarykey_") not in allowed for key in fields):
            raise ValueError(f"unsupported NDB element or field: {node.tag}")
        if (add not in ("0", "1") or clear not in ("0", "1")
                or len(keys) + (index is not None) > 1
                or (inserting and add != "1")
                or (add == "1" and (keys or index is not None or clear == "1"))):
            raise ValueError(f"invalid NDB selector: {node.tag}")
        segment = name_id(node.tag)
        if add == "1":
            segment += f"@{next(ids)}"
        elif keys:
            key = keys[0]
            segment += f":{name_id(key[11:])}={fields.pop(key).encode().hex()}"
        elif index is not None:
            if not re.fullmatch("[0-9]+", index) or int(index) > 0xffffffff:
                raise ValueError(f"invalid NDB index: {index}")
            # BP HUD has stale attachment indices. Resolve the unique keyed
            # descendant within this weapon's AttachmentsInfo instead.
            if (target == hud and node.tag.lower() == "attachments" and not fields
                    and clear == "0" and len(node) == 1 and node[0].tag.lower() == "attachmentinfo"
                    and "primarykey_arkattachmentarchetype" in attributes(node[0])):
                visit(node[0], parent)
                return
            segment += f"#{int(index)}"
        path = parent + [segment]
        before = operations
        if add == "1":
            emit(path, "+")
        if clear == "1":
            emit(path, "!")
        for key, value in fields.items():
            emit(path, name_id(key), value.encode().hex())
        for child in node:
            visit(child, path, add == "1")
        if operations == before:
            raise ValueError(f"empty NDB edit: {node.tag}")

    for node in replace:
        visit(node, [])
    if not operations:
        raise ValueError("empty NDB replacement")
