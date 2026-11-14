"""Structural safety checks for original opt-in GPU capture, not GPU execution."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_frame_capture.cpp').read_text()


class CaptureSafety(unittest.TestCase):
    def test_gpu_capture_never_publishes_to_guest(self):
        capture = SOURCE.split('void FrameCapture::GpuImage(', 1)[1]
        capture = capture.split('bool FrameCapture::IsDisplayBuffer(', 1)[0]
        self.assertNotIn('TryWriteBacking', capture)
        self.assertNotIn('ReadMemory(', capture)
        self.assertEqual(capture.count('!Active() || !WantsGpuBytes(shader)'), 2)
        self.assertEqual(capture.count('gpu_budget.Admit('), 2)

    def test_explicit_enable_and_destination_required(self):
        selected = SOURCE.split('bool WantsGpuBytes(', 1)[1].split('void SaveGpuBytes(', 1)[0]
        self.assertIn('UNCHARTED_CAPTURE_GPU_BYTES', selected)
        self.assertIn('if (!enabled) return false', selected)
        self.assertIn('if (!directory) return;', SOURCE)

    def test_mapping_mutations_invalidate_memo(self):
        raster = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_rasterizer.cpp').read_text()
        self.assertEqual(raster.count('mapping_generation.fetch_add('), 4)
        self.assertIn('memo.Contains(mapping_identity, generation, addr, size)', raster)


if __name__ == '__main__':
    unittest.main()
