"""A board's SD slot for the plugins of a screen (docs/SD_CARD.md): folders, files and photos of a FAT32 or exFAT card, and what the app puts on it.

    sd_card:
      id: ts_sd_card
      clk_pin: GPIO43
      cmd_pin: GPIO44
      data0_pin: GPIO39
      data3_pin: GPIO42

The card is read over SPI (clk, cmd as MOSI, data0 as MISO, data3 as chip select), also where the slot hangs on the pins
of an ESP32-P4's SDMMC controller: that controller carries the Wi-Fi of every P4 screen (the ESP32-C6 beside it), one
command at a time, so a card that is slow to answer or breaks off would hold up the network. The card has a bus of its
own here, and one way for every chip.

Nothing is touched until a plugin asks for the card: a screen without such a plugin starts and runs as it did.
"""
from esphome import pins
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.const import CONF_CLK_PIN, CONF_ID

CODEOWNERS = ["@MaxGramser"]
DEPENDENCIES = ["esp32", "smart_display"]

CONF_CMD_PIN = "cmd_pin"
CONF_DATA0_PIN = "data0_pin"
CONF_DATA3_PIN = "data3_pin"
CONF_DETECT_PIN = "detect_pin"
CONF_POWER_PIN = "power_pin"
CONF_LDO_CHANNEL = "ldo_channel"
CONF_SPI_HOST = "spi_host"

sd_card_ns = cg.esphome_ns.namespace("sd_card")
SdCard = sd_card_ns.class_("SdCard", cg.Component)



def _none(value):
    """A part's word for "this slot has none" (-1), which its substitution holds until a board says otherwise."""
    def check(given):
        if str(given) != str(value):
            raise cv.Invalid(f"{value} for none")
        return value

    return check


# exFAT, the format of every card over 32 GB as it comes from the shop, and a GPT partition table, which a Mac or a PC may
# put on a card it formats. ESP-IDF's FatFs has both and switches them off in a header of its own (ffconf.h, FF_FS_EXFAT
# and FF_LBA64) that no option of the build reaches. So the build makes FatFs from a copy of ESP-IDF's own sources with
# those two lines changed, in its build folder: every file that includes ff.h sees the copy, so no structure differs
# between them. An ESP-IDF whose lines read otherwise stops the build here rather than silently reading FAT32 alone.
EXFAT_CMAKE = r"""
function(tessera_fatfs_exfat)
    idf_component_get_property(lib fatfs COMPONENT_LIB)
    idf_component_get_property(dir fatfs COMPONENT_DIR)
    set(own "${CMAKE_BINARY_DIR}/tessera_fatfs")
    file(COPY "${dir}/src/" DESTINATION "${own}" PATTERN "ffconf.h" EXCLUDE)
    file(READ "${dir}/src/ffconf.h" conf)
    set(changed "${conf}")
    foreach(option FF_FS_EXFAT FF_LBA64)
        set(before "${changed}")
        string(REGEX REPLACE "#define ${option}[ \t]+0" "#define ${option} 1" changed "${before}")
        if("${changed}" STREQUAL "${before}")
            message(FATAL_ERROR "sd_card: ${option} 0 is not in this ESP-IDF's ffconf.h")
        endif()
    endforeach()
    set(had "")
    if(EXISTS "${own}/ffconf.h")
        file(READ "${own}/ffconf.h" had)
    endif()
    if(NOT "${had}" STREQUAL "${changed}")
        file(WRITE "${own}/ffconf.h" "${changed}")
    endif()
    get_target_property(sources ${lib} SOURCES)
    list(TRANSFORM sources REPLACE "^(.*/)?src/(ff|ffunicode)[.]c$" "${own}/\\2.c")
    set_property(TARGET ${lib} PROPERTY SOURCES ${sources})
    target_include_directories(${lib} BEFORE PUBLIC "${own}")
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL tessera_fatfs_exfat)
"""

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(SdCard),
        cv.Required(CONF_CLK_PIN): pins.internal_gpio_output_pin_number,
        cv.Required(CONF_CMD_PIN): pins.internal_gpio_output_pin_number,
        cv.Required(CONF_DATA0_PIN): pins.internal_gpio_input_pin_number,
        cv.Required(CONF_DATA3_PIN): pins.internal_gpio_output_pin_number,
        # Low while a card is in the slot. Without one the card itself is asked every two seconds, while it is used.
        cv.Optional(CONF_DETECT_PIN, default=-1): cv.Any(_none(-1), pins.internal_gpio_input_pin_number),
        # High switches the card's supply on.
        cv.Optional(CONF_POWER_PIN, default=-1): cv.Any(_none(-1), pins.internal_gpio_output_pin_number),
        # An ESP32-P4's own regulator that feeds the pins of the slot (channel 4 on the boards that follow Espressif's).
        cv.Optional(CONF_LDO_CHANNEL, default=0): cv.int_range(min=0, max=4),
        # The chip's SPI controller, 2 or 3: one that the board's display does not have.
        cv.Optional(CONF_SPI_HOST, default=2): cv.one_of(2, 3, int=True),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    from esphome.components.esp32 import (
        add_idf_component,
        add_idf_sdkconfig_option,
        add_src_cmake,
        include_builtin_idf_component,
        require_fatfs,
        require_vfs_dir,
    )

    for name in ("fatfs", "sdmmc", "esp_driver_sdmmc", "esp_driver_sdspi", "wear_levelling"):
        include_builtin_idf_component(name)
    require_fatfs()
    require_vfs_dir()
    add_src_cmake(EXFAT_CMAKE)
    # A file's name in UTF-8, as every other text of the screen: "été.jpg".
    add_idf_sdkconfig_option("CONFIG_FATFS_API_ENCODING_ANSI_OEM", False)
    add_idf_sdkconfig_option("CONFIG_FATFS_API_ENCODING_UTF_8", True)
    # FatFs keeps one sector of a card in memory, and one more for each open file. An SD card's sector is 512 bytes; the
    # 4096 ESP-IDF makes of it is for a FAT on the chip's own flash, which no screen has.
    add_idf_sdkconfig_option("CONFIG_WL_SECTOR_SIZE_4096", False)
    add_idf_sdkconfig_option("CONFIG_WL_SECTOR_SIZE_512", True)
    # A long name's buffer from the heap, a sector for each open file, and those sectors inside FatFs's own structures,
    # which open_file_system_() puts in memory the card's DMA reaches: what every screen had up to ESPHome 2026.11. From
    # 2026.12 the defaults are the stack (with exFAT over 1 KB of it in every call, on a task sized without that), one
    # sector shared by the files that are open, and buffers apart, in PSRAM first.
    add_idf_sdkconfig_option("CONFIG_FATFS_LFN_NONE", False)
    add_idf_sdkconfig_option("CONFIG_FATFS_LFN_STACK", False)
    add_idf_sdkconfig_option("CONFIG_FATFS_LFN_HEAP", True)
    add_idf_sdkconfig_option("CONFIG_FATFS_MAX_LFN", 255)
    add_idf_sdkconfig_option("CONFIG_FATFS_PER_FILE_CACHE", True)
    add_idf_sdkconfig_option("CONFIG_FATFS_USE_DYN_BUFFERS", False)
    # FatFs reads a folder of an exFAT card with this name in an expression, so it has to have a value.
    add_idf_sdkconfig_option("CONFIG_FATFS_USE_LABEL", True)
    # Espressif's software JPEG decoder, the one an ESP32-S3's pictures have (engine_build.py): it scales and turns a
    # photo while it decodes, which the P4's own decoder does not.
    add_idf_component(name="espressif/esp_new_jpeg", ref="1.0.2")

    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_pins(config[CONF_CLK_PIN], config[CONF_CMD_PIN], config[CONF_DATA0_PIN], config[CONF_DATA3_PIN]))
    cg.add(var.set_spi_host(config[CONF_SPI_HOST]))
    cg.add(var.set_detect_pin(config[CONF_DETECT_PIN]))
    cg.add(var.set_power_pin(config[CONF_POWER_PIN]))
    cg.add(var.set_ldo_channel(config[CONF_LDO_CHANNEL]))
