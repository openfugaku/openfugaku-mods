"""Explicit X70 calibration and released-control construction fixtures."""
from tools.emulator.prepare.board_inputs import ABSENT_HOT_SHOE_FLASH_PROFILE

def absent_hot_shoe_flash_profile():
    """Opt-in synthetic SPI0 electrical input; no hot-shoe-flash MCU is emulated.

    Paired with the existing released KEY_FLASH_EXT GPIO input, each
    endpoint10 byte shift samples a fixed-low receive line. No camera SPI0
    wire capture establishes this level or the four-tick shift duration.
    """
    return {'spi0_input_profile': ABSENT_HOT_SHOE_FLASH_PROFILE}


def nominal_power_profile():
    """Synthetic full-battery input selected from captured calibration.

    Actual 0x952d10/0x952b34 classify ADC5=640 as BATT_STS_FULL: the
    captured calibration's full range is560..695, while1016..1023 selects
    BATT_STS_HIGH. Earlier built-in-flash power monitor0x9592d8 also takes its non-low
    branch at640 (both calibrated low thresholds492). The corresponding
    voltage has not been measured. Other analog/MCU inputs remain unresolved.
    """
    samples = [0]*12
    samples[5] = 640
    return {'profile_name': 'nominal-power / unresolved other inputs',
            'adc_samples': tuple(samples)}


def idle_controls_profile():
    """Named synthetic dial/key choices justified by captured calibration.

    Loader table 0x14abc and saved cfgdata thresholds identify ADC3=30..96
    as auto shutter, ADC4=508..561 as zero exposure compensation, and all
    ADC8 key ranges below 967. Predicates 0x93ec58/0x93ec84 identify ADC2
    below465/41 as remote shutter S1/S2; hold it high to release both.
    ADC7=805..845 selects AF while leaving the Function2 button released
    through 0x93efd8/0x93edf8 and captured thresholds0x37a6..0x37bc.
    ADC9=30..90 selects auto aperture (KEY_M_IRIS_A) in the ring table.
    No corresponding voltages were measured.
    """
    profile = nominal_power_profile()
    samples = list(profile['adc_samples'])
    samples[2], samples[3], samples[4], samples[7], samples[8], samples[9] = 0x3ff, 63, 534, 825, 0x3ff, 60
    return {'profile_name': 'idle controls / nominal power / unresolved other inputs',
            'adc_samples': tuple(samples)}


def normal_power_on_profile():
    """Paired with normal_power_on_gpio_profile, with a chosen MCU reset status.

    Status0 and the valid zero-body packet are retained explicit fixtures.
    Stock 0x94774c chooses mode3 with switch-on/released-playback inputs;
    0x93e724 can then proceed through its normal task-creation branch.
    """
    profile = idle_controls_profile()
    profile['boot_reply'] = 0
    profile['profile_name'] = 'virtual normal power-on / idle controls / unresolved MCU and other inputs'
    return profile



def idle_gpio_profile():
    """Released buttons from the loader and stock application key table.

    Port0 bits2/3 release physical S1/S2 according to the actual 0x93f82c
    type4 predicate and 0x93f064 polarity table. Retain ROM source straps,
    release CMD_PUSH, FUNCTION3, DRIVE, PLAY, CMD_LEFT, CMD_RIGHT, DELETE
    and CARD; FLASH_EXT remains absent. GPIO3.0 is high for an empty
    mic/remote socket (active-low KEY_EXT_TERMINAL_DETECT at 0xb630c0).
    GPIO0.1 is high for no HDMI cable (0x971600); GPIO11.2 is explicitly
    low for no hot-shoe flash (record 0xb63170).
    The zero fixture for port2 bit11 selects RECL_MANUAL. GPIO1.1 is high
    for the LCD in its normal, untilted position (low selects LCD_TILT).
    These mechanical positions and other pins are unmeasured, rather than
    universal idle.
    """
    return {'gpio_inputs': {0: 0xc0e, 1: 0x2, 2: 0x1200, 3: 0x309, 11: 0, 12: 0x80},
            'profile_name': 'released known buttons including S1/S2 / absent card, hot-shoe flash, HDMI cable and mic/remote plug / manual lever and normal LCD / unmeasured other pins'}


def normal_power_on_gpio_profile():
    """The selected idle-control fixture with GPIO0 bit5 held on.

    0x94774c permits selected boot modes2/3 only while saved port0 bit5 is
    high (or MCU boot status bit2 is set). The pin's electrical/reset state
    was not captured; this supplies the software-visible virtual switch-on.
    """
    profile = idle_gpio_profile()
    profile['gpio_inputs'][0] |= 0x20
    profile['profile_name'] = 'virtual power switch on / '+profile['profile_name']
    return profile
