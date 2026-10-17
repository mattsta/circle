import unittest

from circle.observation import summarize


class ObservationTests(unittest.TestCase):
    def test_recovery_requires_actual_stale_interval_and_new_frames(self):
        rows = []
        for name, node, width in (("small", 2, 240), ("large", 1, 480)):
            for second in (3, 4, 5, 7, 8, 9, 13, 14, 15):
                rows.append(
                    {
                        "board": name,
                        "elapsed_s": second,
                        "telemetry": {
                            "node": node,
                            "width": width,
                            "radio_ready": True,
                            "touch_ready": True,
                            "session": 123,
                            "frames": second * 25,
                            "received": second * 20,
                            "paired": not 7 <= second < 10,
                        },
                    }
                )
        self.assertEqual(summarize(rows, True)["status"], "passed")
        self.assertEqual(summarize(rows, True, None)["status"], "incomplete or failed")
        for row in rows:
            row["telemetry"]["paired"] = True
        self.assertEqual(summarize(rows, True)["status"], "incomplete or failed")

    def test_no_samples_is_not_success(self):
        self.assertEqual(summarize([], False)["status"], "incomplete or failed")
