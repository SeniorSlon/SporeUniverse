"""Build the resources used by Spore's native stage and editors."""
from struct import pack, pack_into

CNV_TYPE = 0x055ADA24
CNV_GROUP = 0x055ADA23
LOCALE_TYPE = 0x02FAC0B6
LOCALE_GROUP = 0x02FABF01
PNG_TYPE = 0x2F7D0004
STAGE_GROUP = 0x03943A3E  # LivingPlanetStage
UNIVERSE_WHEEL_ART = 0x92A66262  # UniverseWheelPreviewArt
CONTACT = 0x5AC701B1
CLOSE_COMM = 0x01994745
FLAG_COUNT = 154
PROP_TYPE = 0x00B1B104
FLORA_PAINT_MANIFEST_GROUP = 0x406B7B15
FLORA_PAINT_MANIFEST = 0x7BA4F943  # AtlasFloraPaintManifest
PALETTE_CONFIG = 0x406B0100
TEMPLATE_MANIFEST = 0x7B5E1224
PARENT = 0x00B2CCCB
VALID_EDITOR_KEYS = 0x053878D0
KEY_VALUE_TYPE = 0x0020
KEY_ARRAY_FLAGS = 0x009C
EDITOR_CONFIG = 0x40600100
ATLAS_FLORA_EDITOR = 0xB7508723
STOCK_FLORA_EDITOR = 0x1C7ECA95
EDITOR_RIGBLOCKS = 0x40606000
RW4_TYPE = 0x2F4E681B
EDITOR_BACKGROUND = 0x021B35A0
EDITOR_PEDESTAL = 0xB00DB7BD
FLORA_BACKGROUND = 0x89FEF620  # fe_editor_dias
FLORA_PEDESTAL = 0x65285AB9  # fe_editor_background


def key_property(property_id, instance, kind, group):
    return pack(">IHH", property_id, KEY_VALUE_TYPE, 0) + pack("<4I", instance, kind, group, 0)


def flora_paint_manifest():
    # Some shipped plants use these two creature bases. The flora palette
    # loads the paints, but its original validation manifest omits them.
    plant_base_paints = (0x9C359D13, 0xF68E1A21)  # skinpaint_base_vgcats, skinpaint_base_granite
    content = (
        pack(">I", 2)
        + key_property(PARENT, TEMPLATE_MANIFEST, PROP_TYPE, PALETTE_CONFIG)
        + pack(">IHHII", VALID_EDITOR_KEYS, KEY_VALUE_TYPE, KEY_ARRAY_FLAGS, len(plant_base_paints), 12)
        + b"".join(pack("<3I", paint, 0, 0) for paint in plant_base_paints)
    )
    return PROP_TYPE, FLORA_PAINT_MANIFEST_GROUP, FLORA_PAINT_MANIFEST, content


def flora_editor_setup():
    content = (
        pack(">I", 3)
        + key_property(PARENT, STOCK_FLORA_EDITOR, PROP_TYPE, EDITOR_CONFIG)
        + key_property(EDITOR_BACKGROUND, FLORA_BACKGROUND, RW4_TYPE, EDITOR_RIGBLOCKS)
        + key_property(EDITOR_PEDESTAL, FLORA_PEDESTAL, RW4_TYPE, EDITOR_RIGBLOCKS)
    )
    return PROP_TYPE, EDITOR_CONFIG, ATLAS_FLORA_EDITOR, content


def contact_resources():
    name = b"living_planet_contact"

    def text(line):
        return bytes(2 * FLAG_COUNT) + pack(">3I", line, CONTACT, 0)

    response = (
        bytes(4 * FLAG_COUNT)
        + pack("<5I", CLOSE_COMM, 0, 0, 0, 1)
        + text(2)
        + bytes(16)
    )
    conversation = (
        pack("<3I", 0, 1, CONTACT)
        + pack(">I", len(name))
        + name
        + bytes(5)
        + pack("<5I", 0xFFFFFFFF, 0, 0, 0, 1)
        + text(1)
        + pack("<I", 1)
        + response
        + bytes(8)
    )
    locale = (
        "0x00000001 Капитан, леса на разных континентах пульсируют в одном ритме. "
        "Семя, которое мы взяли на поверхности, отозвалось на тот же сигнал прямо в контейнере. "
        "Предлагаю снизиться над районом, откуда мы взяли образец, и выяснить, что его будит.\r\n"
        "0x00000002 Снизиться и проверить сигнал\r\n"
    ).encode("utf-8-sig")
    return (
        (CNV_TYPE, CNV_GROUP, CONTACT, conversation),
        (LOCALE_TYPE, LOCALE_GROUP, CONTACT, locale),
    )


def build_dialogue_package(destination, wheel_illustration):
    write_package(destination, (*contact_resources(), flora_paint_manifest(), flora_editor_setup(),
                               (PNG_TYPE, STAGE_GROUP, UNIVERSE_WHEEL_ART, wheel_illustration.read_bytes())))


def write_package(destination, records):
    records = sorted(records)
    header = bytearray(96)
    header[:4] = b"DBPF"
    pack_into("<I", header, 4, 3)
    payload = bytearray()
    index = bytearray(pack("<2I", 4, 0))
    for kind, group, instance, content in records:
        offset = len(header) + len(payload)
        index.extend(pack("<6IHBB", kind, group, instance, offset, len(content) | 0x80000000,
                          len(content), 0, 1, 0))
        payload.extend(content)
    pack_into("<I", header, 36, len(records))
    pack_into("<I", header, 44, len(index))
    pack_into("<2I", header, 60, 3, len(header) + len(payload))
    destination.write_bytes(header + payload + index)
