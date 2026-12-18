/*****************************************************************************
 * @file pins.h
 * @brief Pin definitions for dev board
 * 
 * This header defines all GPIO pin assignments for the system peripherals:
 * - Analog button array (using voltage divider)
 * - SPI OLED display (SH1106)
 * - RS-485 interfaces (dual channels using HW-519 modules)
 * - Relay control
 * - CAN bus interface (MCP2515)
 * 
 * 
 * Author(s): Doug Mendonca, Liam O'Brien
 *****************************************************************************/

#pragma once

// Board Version 1 - 2025 
#if defined(BOARD_VER_V1)
    // analog button array (voltage divider)
    #ifdef CONFIG_IDF_TARGET_ESP32S3
        #define ANALOG_BTN_PIN  A0 //GPIO1
    #elif defined(CONFIG_IDF_TARGET_ESP32C3)
        #define ANALOG_BTN_PIN  A0
    #else
        #define ANALOG_BTN_PIN  A7
    #endif

    // ==================== SPI DISPLAY ====================
    #define DISPLAY_RST_PIN 46  //Reset
    #define DISPLAY_DC_PIN 3    //Data clock
    #define DISPLAY_CS_PIN 9    //Chip select

    // ==================== RS485 INTERFACE ================
    
    // ==================== Correct Boards  ================
    //BLUE Client Modbus
    #define RS485_RX_1             GPIO_NUM_6   // RX here maps to RS485 HW-519 module's silk screen "RXD"
    #define RS485_TX_1             GPIO_NUM_7   // TX here maps to RS485 HW-519 module's silk screen "TXD"

    #define RS485_RX_2             GPIO_NUM_15  // RX here maps to RS485 HW-519 module's silk screen "RXD"
    #define RS485_TX_2             GPIO_NUM_16  // TX here maps to RS485 HW-519 module's silk screen "TXD"

    // ==================== RELAY ==========================
    #define RELAY_1_PIN 38  //Pin to toggle the onboard SSR

    // ==================== CAN INTERFACE (MCP2515) ==================
    #define CAN0_CS     2   //SPI chip select
    #define CAN0_SO     42  //SPI MISO
    #define CAN0_SI     41  //SPI MOSI
    #define CAN0_SCK    8   //SPI clock
    #define CAN0_INT    17  //Message interrupt output

// Board Version 2 - 2025 
#elif defined(BOARD_VER_V2)
    // analog button array (voltage divider)
    #ifdef CONFIG_IDF_TARGET_ESP32S3
        #define ANALOG_BTN_PIN  A0 //GPIO1
    #elif defined(CONFIG_IDF_TARGET_ESP32C3)
        #define ANALOG_BTN_PIN  A0
    #else
        #define ANALOG_BTN_PIN  A7
    #endif

    // ==================== SPI DISPLAY ====================
    #define DISPLAY_RST_PIN 46  //Reset
    #define DISPLAY_DC_PIN 3    //Data clock
    #define DISPLAY_CS_PIN 9    //Chip select

    // ==================== RS485 INTERFACE ================
    // ==================== Wrong Boards ================
    //BLUE Client Modbus
    #define RS485_RX_1             GPIO_NUM_15   // RX here maps to RS485 HW-519 module's silk screen "RXD"
    #define RS485_TX_1             GPIO_NUM_16   // TX here maps to RS485 HW-519 module's silk screen "TXD"

    //GREEN Server Modbus
    #define RS485_RX_2             GPIO_NUM_6  // RX here maps to RS485 HW-519 module's silk screen "RXD"
    #define RS485_TX_2             GPIO_NUM_7  // TX here maps to RS485 HW-519 module's silk screen "TXD"

    // ==================== RELAY ==========================
    #define RELAY_1_PIN 38  //Pin to toggle the onboard SSR

    // ==================== CAN INTERFACE (MCP2515) ==================
    #define CAN0_CS     2   //SPI chip select
    #define CAN0_SO     42  //SPI MISO
    #define CAN0_SI     41  //SPI MOSI
    #define CAN0_SCK    8   //SPI clock
    #define CAN0_INT    17  //Message interrupt output

#elif defined(BOARD_VER_V3)
    // esp32s3 devkitc n16r8 onboard rgbw led
    #define RGBLED_DATA_PIN 48  

    // analog button array (voltage divider)
    #ifdef CONFIG_IDF_TARGET_ESP32S3
    #define ANALOG_BTN_PIN  A0 //GPIO1
    #elif defined(CONFIG_IDF_TARGET_ESP32C3)
    #define ANALOG_BTN_PIN  A0
    #else
    #define ANALOG_BTN_PIN  A7
    #endif

    // ==================== SD CARD ====================
    // Verified by Liam April 23 2026 
    #define SD_CS GPIO_NUM_10
    #define SD_CLK GPIO_NUM_12
    #define SD_MOSI GPIO_NUM_11
    #define SD_MISO GPIO_NUM_13

    // ==================== Ethernet Interface ====================
    // Verified by Liam May 1 2026 
    #define ETH_CS GPIO_NUM_9
    #define ETH_CLK GPIO_NUM_12
    #define ETH_MOSI GPIO_NUM_11
    #define ETH_MISO GPIO_NUM_13
    #define ETH_RST GPIO_NUM_3

    // ==================== SPI OLED DISPLAY ====================
    // Verified by Liam April 23 2026
    #define DISPLAY_RST_PIN  GPIO_NUM_8     // RST
    #define DISPLAY_CLK_PIN GPIO_NUM_12     // CLK
    #define DISPLAY_MOSI_PIN GPIO_NUM_11    // MOSI
    #define DISPLAY_DC_PIN GPIO_NUM_18      // DC
    #define DISPLAY_CS_PIN GPIO_NUM_17      // CS

    // ==================== RS485 INTERFACE ================

    // ==================== NESL EMS Controller PCB 865B Pinout ==========================
    // Pin 42 = HW-RXD "Modbus 1 - Master" (connects to "Temp Senser" modbus)
    // Pin 7 = HW-TXD "Modbus 1 - Master" (connects to "Temp Senser" modbus)

    // Pin 6 = HW-RXD "Modbus 2 - Client" (second modbus SD - card side)
    // Pin 4 = HW-TXD "Modbus 2 - Client" (second modbus SD - card side)

    // -----------------    RS485_1 INTERFACE   -----------------------
    #define RS485_1_RX  GPIO_NUM_42  // Connects to HW-519 RXD
    #define RS485_1_TX  GPIO_NUM_7   // Connects to HW-519 TXD
    
    // -----------------    RS485_2 INTERFACE   -----------------------
    #define RS485_2_RX  GPIO_NUM_6 // Connects to HW-519 RXD
    #define RS485_2_TX  GPIO_NUM_4 // Connects to HW-519 RXD

    // ============ MD0630 LEAKAGE ALARM OUTPUTS (S6-A, sense only) ============
    // The MD0630 asserts hardware alarm outputs when leakage trips. We SENSE them
    // through a 4.7k series resistor into INPUT_PULLUP GPIO (read-only: log + MQTT,
    // never the trip). Pins below are SORTED OUT on the bare ESP32-S3-DevKitC-1
    // header (GPIO 33/34 are NOT broken out on the devkit — they were 865B-only).
    // GPIO 39/40/21 are free, non-strapping, and on the right header of the devkit.
    // On a custom PCB (e.g. 865B), remap these to whatever that board routes.
    #define MD0630_ALARM_AC_PIN     GPIO_NUM_39  // AC leakage alarm output (AO)
    #define MD0630_ALARM_DC_PIN     GPIO_NUM_40  // DC leakage alarm output (DO)
    #define MD0630_ALARM_FAULT_PIN  GPIO_NUM_21  // general fault / self-test output (AD)

    // ==================== RELAY ==========================
    #define RELAY_1_PIN 38  //Pin to toggle the onboard SSR, solid state relay - 5 vdc TTL TBD for larger ssr

    // ==================== I2C 8-ch SSR (PCF8574 module) ===
    // EMS 865B: use the vertical header labeled GND, 5V, SDA, SCL - wire to the SSR
    // module screw terminal (+5V, GND, SCL, SDA) pin-for-pin (SDA->SDA, SCL->SCL).
    // These GPIOs must match how the 865B PCB routes that header to the ESP32-S3.
    // Defaults 4/5 match spare pins on the V001 pinout; if I2C scan finds nothing, ask
    // NESL for the 865B netlist or probe which module pins connect to which ESP pins.
    #define I2C_SSR_SDA_GPIO     14
    #define I2C_SSR_SCL_GPIO     20
    // PCF8574: 0x20-0x27 from DIP A2/A1/A0. PCF8574A often uses 0x38-0x3F.
    #define PCF8574_I2C_ADDR   0x27

    // ==================== CAN INTERFACE (MCP2515) ==================
    // Uses a separate SPIClass (canSPI) — does NOT share pins with the OLED SPI bus
    // (OLED occupies GPIO 11/12/13 via the default SPI instance).
    // TODO(PCB 865B.4 schematic): current CAN pin choices conflict if CAN is
    // enabled with the active OLED/ATM90E32 wiring. CAN0_SI=GPIO16 appears to
    // overlap ATM90E32 CS1-2, and CAN0_SCK=GPIO17 overlaps OLED-CS. Keep
    // ENABLE_CAN disabled until CAN wiring is revalidated.
    #define CAN0_CS     GPIO_NUM_41  // SPI chip select
    #define CAN0_SO     GPIO_NUM_45  // SPI MISO
    #define CAN0_SI     GPIO_NUM_16  // SPI MOSI
    #define CAN0_SCK    GPIO_NUM_17  // SPI clock
    #define CAN0_INT    GPIO_NUM_1  // MCP2515 interrupt output (active-low)

    // ==================== ATM90E32 6-CHANNEL SPI METER ====================
    // This firmware must run unmodified on EVPE hardware, so the whole SPI
    // pin map below is aligned to the EVPE deployment.
    //
    // SPI BUS: EVPE calls a bare SPI.begin() with no arguments (EVPE
    // src/main.cpp:165,237), so it runs on the arduino-esp32 ESP32-S3 variant
    // defaults declared in variants/esp32s3/pins_arduino.h:
    //     SS=10, MOSI=11, MISO=13, SCK=12
    // Those are byte-for-byte what this board already used, so the bus pins are
    // unchanged and SD_CS=10 also matches. EVPE defines no explicit
    // SD_MOSI/SD_MISO/SD_SCLK for the S3 (its lib/sdcard/sdcard.h blocks are
    // NODEMCU / DEVKITV1 / HELTEC only), so there is nothing further to port:
    // both projects are on the same physical bus.
    //
    // Keep these three defines in sync with SD_*/ETH_*/DISPLAY_* above; they
    // all describe the one shared bus, and the CS lines are what separate the
    // devices on it.
    #define ATM90E32_MOSI        GPIO_NUM_11  // Shared SPI bus (OLED/SD/ETH)
    #define ATM90E32_MISO        GPIO_NUM_13  // Shared SPI bus (OLED/SD/ETH)
    #define ATM90E32_CLK         GPIO_NUM_12  // Shared SPI bus (OLED/SD/ETH)

    // ---- Chip selects: 2 ICs per board, up to 3 stacked CircuitSetup boards ----
    // Values adopted from the EVPE deployment (EVPE include/pins.h, ESP32-S3
    // branch), which runs this exact 3-board stack in the field. The comment on
    // each line gives the number silk-screened on the CircuitSetup board, which
    // does NOT match the ESP32 GPIO it is wired to.
    //
    // Board 1 = Phase A/1, Board 2 = Phase B/2, Board 3 = Phase C/3.
    // All three pairs are always compiled in (see ATM90E32_MAX_BOARDS,
    // meter_atm90e32.h); how many are actually commissioned/polled is a
    // runtime setting (data/config.json's "atm90e32_calibration.active_boards" -
    // see atm90e32_active_board_count(), atm90e32_calibration.h/.cpp), not a
    // compile-time one.
    #define ATM90E32_IC1_CS      GPIO_NUM_15  // board 1 CT1-3  (cs.us "CS")
    #define ATM90E32_IC2_CS      GPIO_NUM_16  // board 1 CT4-6  (cs.us "CS2")
    // Board 2 CS1/CS2 - briefly "corrected" 18 Dec 2026 to match EVPE's
    // src/energy_meter.cpp array (CS1[1]=2, CS2[1]=47 for ESP32-S3), then
    // REVERTED the same day after board 1 (index 1, this board, in the
    // 0-indexed numbering the serial log uses) stopped responding entirely
    // (SysStatus0=0xFFFF every poll) once that swap was flashed. Visual
    // inspection of the physical CS jumpers on this specific unit confirmed
    // the ORIGINAL mapping below was correct all along: CT1-3 jumpered to
    // silkscreen "pin 0" (GPIO47), CT4-6 to silkscreen "pin 16" (GPIO2) -
    // EVPE's array just doesn't apply to this deployment's physical wiring.
    #define ATM90E32_IC1_CS_1    GPIO_NUM_47  // board 2 CT1-3  (cs.us pin 0)
    #define ATM90E32_IC2_CS_1    GPIO_NUM_2   // board 2 CT4-6  (cs.us pin 16)
    #define ATM90E32_IC1_CS_2    GPIO_NUM_21  // board 3 CT1-3  (cs.us pin 15)
    #define ATM90E32_IC2_CS_2    GPIO_NUM_19  // board 3 CT4-6  (cs.us pin 17)

    // NOTE(IC2 board 1): this was GPIO18 and is now GPIO16, which resolves the
    // long-standing conflict flagged below and in README.md — GPIO18 is OLED-DC
    // on the 865B.4 schematic. EVPE independently uses 16 for the same IC, so
    // the schematic's "CS1-2 -> GPIO16" reading is confirmed. GPIO18 is now free
    // for OLED-DC, so ENABLE_OLED_DISPLAY and METER_TYPE_ATM90E32 no longer
    // collide on a single board.
    //
    // CONFLICTS - permanent now that all 3 board pairs are always compiled in
    // (main.cpp's spi_cs_init() deasserts all three unconditionally, so these
    // pins are claimed whether or not that board is actually commissioned):
    //   GPIO21 (board 3 IC1) collides with MD0630_ALARM_FAULT_PIN above.
    //           ENABLE_LEAKAGE_MD0630 + LEAKAGE_ALARM_SENSE cannot be used
    //           with METER_TYPE_ATM90E32 at all without moving one of them.
    //           A compile-time #error in meter_atm90e32.h enforces this.
    //   GPIO19  (board 3 IC2) is USB D-. Native USB CDC is already unusable on
    //           this board (GPIO20 is I2C_SSR_SCL), and the console runs on
    //           UART0 (43/44), so this is safe here - but do not enable
    //           ARDUINO_USB_CDC_ON_BOOT.
    //   GPIO2 and GPIO47 (board 2) are also always claimed now; both were
    //           otherwise-free spares, so plan any new peripheral around that.
#endif

