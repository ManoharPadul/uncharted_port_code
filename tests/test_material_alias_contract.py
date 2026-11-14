"""Structural integration checks, not GPU material/visual verification."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
HLE = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_shader_hle.cpp').read_text()
TEXTURES = (ROOT / 'gpu/shadps4/video_core/texture_cache/texture_cache.cpp').read_text()
TEXTURE_HEADER = (ROOT / 'gpu/shadps4/video_core/texture_cache/texture_cache.h').read_text()
RASTERIZER = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_rasterizer.cpp').read_text()


class MaterialAliasContract(unittest.TestCase):
    def test_successful_material_hle_publishes_image_aliases(self):
        branch = HLE.split('const bool copied = MaterialCopy::Execute(', 1)[1]
        branch = branch.split('if (BbStats::enabled)', 1)[0]
        publish = branch.split('if (copied)', 1)[1]
        self.assertIn('InvalidateMemoryFromGPU(dst.base_address, size, true)', publish)

    def test_general_scalar_hle_also_publishes_image_aliases(self):
        branch = HLE.split('// The GPU\'s copy of the destination is refreshed', 1)[1]
        branch = branch.split('bool IsGuestMemoryShaderHLE', 1)[0]
        self.assertLess(branch.index('buffer_cache.InvalidateMemory('),
                        branch.index('GetTextureCache().InvalidateMemoryFromGPU('))
        self.assertIn('InvalidateMemoryFromGPU(dst.base_address, size, true)', branch)

    def test_scalar_gpu_fallback_publishes_before_dispatch(self):
        branch = HLE.split('if (!small_sync || size >= 1_MB) {', 1)[1].split('}', 1)[0]
        self.assertIn('InvalidateMemoryFromGPU(dst.base_address, size, true)', branch)
        self.assertLess(branch.index('InvalidateMemoryFromGPU('), branch.index('return false;'))

    def test_dma_copy_excludes_gds_destination(self):
        branch = RASTERIZER.split('void Rasterizer::CopyBuffer(', 1)[1]
        self.assertRegex(branch, r'if \(!dst_gds\)\s*\{\s*'
                         r'texture_cache\.InvalidateMemoryFromGPU\(dst, num_bytes, true\);\s*\}')

    def test_raw_storage_binding_keeps_exact_base_default(self):
        self.assertIn('bool whole_range = false', TEXTURE_HEADER)
        self.assertRegex(RASTERIZER, r'if \(desc\.is_written\)\s*\{\s*'
                         r'//[^\n]*\n\s*texture_cache\.InvalidateMemoryFromGPU'
                         r'\(vsharp\.base_address, size\);')

    def test_overlap_invalidation_cannot_keep_equal_cpu_hashes(self):
        method = TEXTURES.split('void TextureCache::InvalidateMemoryFromGPU(', 1)[1]
        method = method.split('void TextureCache::UnmapMemory(', 1)[0]
        self.assertIn('Coherency::ShouldInvalidateGpuWrite(', method)
        self.assertIn('address, max_size, whole_range)', method)
        self.assertIn('ImageFlagBits::GpuDirty', method)
        self.assertNotIn('image.info.guest_address != address', method)
        self.assertNotIn('KeepGpuMip(', method)

    def test_refresh_cpu_hash_shortcut_respects_gpu_alias_writes(self):
        method = TEXTURES.split('void TextureCache::RefreshImage(', 1)[1]
        shortcut = method.split('const u32 num_layers', 1)[0]
        self.assertIn('Coherency::CheckMaybeCpuHash(', shortcut)
        self.assertIn('True(image.flags & ImageFlagBits::GpuDirty)', shortcut)

    def test_critical_gc_reaches_younger_images_and_preserves_owner_guard(self):
        method = TEXTURES.split('void TextureCache::GarbageCollectImages()', 1)[1]
        method = method.split('void TextureCache::GarbageCollectSamplers()', 1)[0]
        ages = re.search(r'ticks_to_destroy = aggresive \? (\d+) : pressured \? (\d+) : (\d+);',
                         method)
        self.assertIsNotNone(ages)
        critical, pressure, normal = map(int, ages.groups())
        self.assertEqual((critical, pressure, normal), (40, 80, 16))
        # An image idle for 60 ticks survives pressure, then qualifies under critical pressure.
        self.assertFalse(60 > pressure)
        self.assertTrue(60 > critical)
        self.assertIn('Coherency::CanEvictImage(True(image.flags & ImageFlagBits::GpuModified),',
                      method)
        self.assertLess(method.index('Coherency::CanEvictImage('), method.index('FreeImage('))

    def test_registered_image_bytes_are_balanced_and_reported_separately(self):
        self.assertIn('u64 registered_image_bytes = 0;', TEXTURE_HEADER)
        for name, op in [('RegisterImage', '+='), ('UnregisterImage', '-=')]:
            method = TEXTURES.split(f'void TextureCache::{name}(', 1)[1].split('\n}', 1)[0]
            self.assertIn(f'registered_image_bytes {op} Common::AlignUp(image.info.guest_size, 1024);',
                          method)
        self.assertEqual(TEXTURES.count('registered_image_bytes'), 3)
        self.assertIn('(registered images: %llu MiB guest size)', TEXTURES)
        self.assertIn('(unsigned long long)(registered_image_bytes >> 20)', TEXTURES)


if __name__ == '__main__':
    unittest.main()
