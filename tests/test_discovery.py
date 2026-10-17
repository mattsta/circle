import unittest

from circle.discovery import parse_registry


class DiscoveryTests(unittest.TestCase):
    def test_identical_boards_and_nested_hub_keep_correct_identity(self):
        registry = """+-o Hub <class IOUSBHostDevice, id 1>
  | "idVendor" = 999
  | "idProduct" = 1
  +-o First <class IOUSBHostDevice, id 2>
  | | "idVendor" = 12346
  | | "idProduct" = 4097
  | | "USB Serial Number" = "first"
  | +-o Client <class IOSerialBSDClient, id 3>
  |       "IOCalloutDevice" = "/dev/cu.first"
  +-o Second <class IOUSBHostDevice, id 4>
    | "idVendor" = 12346
    | "idProduct" = 4097
    | "USB Serial Number" = "second"
    +-o Client <class IOSerialBSDClient, id 5>
          "IOCalloutDevice" = "/dev/cu.second"
"""
        devices = parse_registry(registry + registry)
        self.assertEqual([d.serial for d in devices], ["first", "second"])
        self.assertTrue(all(d.is_espressif for d in devices))

    def test_non_usb_serial_is_ignored(self):
        self.assertEqual(
            parse_registry("""+-o Client <class IOSerialBSDClient, id 1>
    "IOCalloutDevice" = "/dev/cu.Bluetooth-Incoming-Port"
"""),
            [],
        )
