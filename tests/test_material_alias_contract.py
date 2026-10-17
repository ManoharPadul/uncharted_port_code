"""Structural integration checks, not GPU material/visual verification."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
HLE = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_shader_hle.cpp').read_text()
TEXTURES = (ROOT / 'gpu/shadps4/video_core/texture_cache/texture_cache.cpp').read_text()


class MaterialAliasContract(unittest.TestCase):
    def test_successful_material_hle_publishes_image_aliases(self):
        branch = HLE.split('const bool copied = MaterialCopy::Execute(', 1)[1]
        branch = branch.split('if (BbStats::enabled)', 1)[0]
        publish = branch.split('if (copied)', 1)[1]
        self.assertIn('InvalidateMemoryFromGPU(dst.base_address, size)', publish)

    def test_general_scalar_hle_also_publishes_image_aliases(self):
        branch = HLE.split('// The GPU\'s copy of the destination is refreshed', 1)[1]
        branch = branch.split('bool IsGuestMemoryShaderHLE', 1)[0]
        self.assertLess(branch.index('buffer_cache.InvalidateMemory('),
                        branch.index('GetTextureCache().InvalidateMemoryFromGPU('))

    def test_overlap_invalidation_cannot_keep_equal_cpu_hashes(self):
        method = TEXTURES.split('void TextureCache::InvalidateMemoryFromGPU(', 1)[1]
        method = method.split('void TextureCache::UnmapMemory(', 1)[0]
        self.assertIn('GpuWriteOverlapsImage(', method)
        self.assertIn('ImageFlagBits::GpuDirty', method)
        self.assertNotIn('image.info.guest_address != address', method)
        self.assertNotIn('KeepGpuMip(', method)


if __name__ == '__main__':
    unittest.main()
