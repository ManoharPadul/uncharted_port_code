"""Source integration checks supplement the executable Zydis/Xbyak plan tests."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
BC = ROOT / 'gpu/shadps4/video_core/buffer_cache'
VK = ROOT / 'gpu/shadps4/video_core/renderer_vulkan'
HEADER = (BC / 'buffer_cache.h').read_text()
SOURCE = (BC / 'buffer_cache.cpp').read_text()
RASTERIZER = (VK / 'vk_rasterizer.cpp').read_text()
INFO = (ROOT / 'gpu/shadps4/shader_recompiler/info.h').read_text()
PLAN = (VK / 'srt_sync_plan.h').read_text()


class SrtSyncContract(unittest.TestCase):
    def test_weapon_isolation_precedes_any_plan_or_ownership_work(self):
        sync = RASTERIZER.split('bool Rasterizer::SyncSrtTables(', 1)[1].split('\ninline ', 1)[0]
        self.assertIn('UNCHARTED_WEAPON_TABLE_SYNC_TEST', sync)
        self.assertIn('info.sw_stage != Shader::SwStage::Fragment', sync)
        self.assertIn('info.pgm_hash != 0xb0c866cdULL', sync)
        self.assertLess(sync.index('if (weapon_only &&'), sync.index('const auto& srt ='))
        self.assertLess(sync.index('if (weapon_only &&'), sync.index('srt_plans.find'))

    def test_invalid_table_uses_native_recovery_not_publication_failure(self):
        sync = RASTERIZER.split('bool Rasterizer::SyncSrtTables(', 1)[1].split('\ninline ', 1)[0]
        self.assertIn('return !sink.publication_failed;', sync)
        self.assertIn('invalid/optional table; using native guarded walker recovery', sync)
        self.assertIn('failed_address', sync)
        publish = sync.split('bool DownloadExact(', 1)[1].split('bool Sync(', 1)[0]
        self.assertLess(publish.index('if (!Mapped(address, size)) return false;'),
                        publish.index('publication_failed = true;'))
        self.assertIn('if (!r.buffer_cache.SyncSrtRange(address, size)) {', publish)
        exact = SOURCE.split('bool BufferCache::SyncSrtRange(', 1)[1].split('\nbool ', 1)[0]
        self.assertNotIn('address % 4', exact)
        self.assertNotIn('size % 4', exact)

    def test_failed_hook_stops_without_fabricating_flat_data(self):
        failure = INFO.split('hook && !hook->run(hook->owner, *this)) {', 1)[1].split('\n            }', 1)[0]
        self.assertIn('UNREACHABLE_MSG(', failure)
        self.assertIn('shader {:#016x}', failure)
        self.assertIn('pgm_hash', failure)
        for forbidden in ('std::fill', 'memset', 'return;', 'ASSERT_MSG('):
            self.assertNotIn(forbidden, failure)

    def test_plan_checks_individual_reads_not_unused_extent(self):
        execute = PLAN.split('bool Execute(', 1)[1].split('// Both probes', 1)[0]
        self.assertNotIn('sink.Mapped(', execute)
        self.assertIn('CheckedRange(table, read.offset, read.size, at)', execute)
        self.assertIn('sink.Sync(at, read.size)', execute)
        sync = RASTERIZER.split('bool Sync(VAddr address, u64 size)', 1)[1].split('\n        }', 1)[0]
        self.assertIn('Mapped(address, size)', sync)

    def test_all_mutations_route_through_conditional_wrappers(self):
        # Scan every video-core source, so a new mutation outside BufferCache fails too.
        hits = []
        for path in (ROOT / 'gpu/shadps4/video_core').rglob('*'):
            if path.suffix in ('.h', '.cpp'):
                for method in re.findall(r'gpu_modified_ranges\s*\.\s*(Add|Subtract|Clear)\s*\(',
                                         path.read_text()):
                    hits.append((path, method))
        self.assertCountEqual(hits, [(BC / 'buffer_cache.h', method)
                                     for method in ('Add', 'Subtract', 'Clear')])
        for method in ('Add', 'Subtract', 'Clear'):
            body = HEADER.split(f'void GpuRanges{method}(', 1)[1].split('\n    }', 1)[0]
            self.assertIn('std::unique_lock lock{gpu_ranges_mutex, std::defer_lock};', body)
            self.assertIn('if (gpu_ranges_shared_enabled) lock.lock();', body)
            self.assertIn(f'gpu_modified_ranges.{method}(', body)
            for forbidden in ('Drain', 'Finish', 'scheduler', 'runtime', 'Download'):
                self.assertNotIn(forbidden, body)

    def test_enabled_once_and_shared_query_has_precondition(self):
        self.assertIn('const bool gpu_ranges_shared_enabled;', HEADER)
        initializer = SOURCE.split('gpu_ranges_shared_enabled{[] {', 1)[1].split('}()},', 1)[0]
        self.assertIn('std::getenv("UNCHARTED_SRT_SYNC")', initializer)
        self.assertIn('std::string_view{value} == "1"', initializer)
        self.assertIn('IsUncharted2ExecutableSelected()', initializer)
        self.assertIn('IsUncharted3ExecutableSelected()', initializer)
        self.assertNotIn('IsUncharted1ExecutableSelected()', initializer)
        query = HEADER.split('bool IsRangeGpuWrittenShared(', 1)[1].split('\n    }', 1)[0]
        self.assertLess(query.index('ASSERT_MSG(gpu_ranges_shared_enabled'),
                        query.index('std::shared_lock'))
        owner_query = HEADER.split('bool IsRangeGpuWritten(', 1)[1].split('\n    }', 1)[0]
        self.assertNotIn('lock', owner_query)
        self.assertIn('if (buffer_cache.SrtSyncEnabled()) {', RASTERIZER)

    def test_hook_is_worker_safe_and_exact_download_is_ordered(self):
        sync = RASTERIZER.split('bool Rasterizer::SyncSrtTables(', 1)[1].split('\ninline ', 1)[0]
        self.assertLess(sync.index('if (runtime_fault_recover || !OnStageA()) return true;'),
                        sync.index('srt_plans.find('))
        self.assertNotIn('IsRegionGpuModified', sync)
        exact = SOURCE.split('bool BufferCache::SyncSrtRange(', 1)[1].split('\nbool ', 1)[0]
        self.assertIn('DownloadMemory(arena, address, size, true)', exact)
        self.assertNotIn('lock', exact.replace('block_shift', ''))
        post = RASTERIZER.split('void Rasterizer::PostDraw(', 1)[1].split('void Rasterizer::RetireSubmission', 1)[0]
        self.assertLess(post.index('draw_pipe->Commit('), post.rindex('NotePendingGpuWrite('))
        self.assertIn('if (buffer_cache.SrtSyncEnabled()) {', post)


if __name__ == '__main__':
    unittest.main()
