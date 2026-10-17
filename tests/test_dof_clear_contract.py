"""CPU-only source contracts; these do not prove GPU image quality or performance."""
from pathlib import Path
import unittest

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (ROOT / 'gpu/shadps4/video_core/renderer_vulkan/vk_rasterizer.cpp').read_text()


def body(start, end):
    return SOURCE.split(start, 1)[1].split(end, 1)[0]


class DofClearContract(unittest.TestCase):
    def test_clear_submits_transitions_outside_rendering(self):
        clear = body('void Rasterizer::ClearUnchartedDofMask(',
                     'RenderState Rasterizer::BeginRendering(')
        commands = ['PrepareRenderState(pipeline)', 'BeginRendering(pipeline)',
                    'attachment.clear_value = {}', 'attachment.is_clear = 1',
                    'scheduler.EndRendering()', 'runtime.FlushBarriers()',
                    'scheduler.BeginRendering(state)', 'scheduler.EndRendering()',
                    'begin_memo.valid = false']
        cursor = 0
        for command in commands:
            with self.subTest(command=command):
                cursor = clear.index(command, cursor) + len(command)
        self.assertNotIn('scheduler.Finish(', clear)  # No CPU/GPU idle wait per mask.

    def test_all_draw_record_paths_use_clear(self):
        for start, end in [('void Rasterizer::DrawRecord(', 'void Rasterizer::DrawIndirect('),
                           ('void Rasterizer::DrawIndirectRecord(', 'void Rasterizer::Dispatch(')]:
            with self.subTest(path=start):
                draw = body(start, end)
                self.assertIn('ShouldDisableUnchartedDofMaskPass(*pipeline, Regs())', draw)
                self.assertIn('ClearUnchartedDofMask(pipeline);', draw)

    def test_detector_cannot_read_the_scanners_live_registers(self):
        gate = body('static bool ShouldDisableUnchartedDofMaskPass(',
                    'void Rasterizer::DrawRecord(')
        self.assertIn('const AmdGpu::Regs& regs', gate)
        self.assertNotIn('liverpool.regs', gate)
        self.assertNotIn('liverpool->regs', gate)

    def test_mask_selection_independent_of_resolution_and_upscaler(self):
        gate = body('static bool ShouldDisableUnchartedDofMaskPass(',
                    'void Rasterizer::DrawRecord(')
        for term in ('IsUncharted2ExecutableSelected', 'IsUncharted3ExecutableSelected',
                     '0x4c610459', '0xd05ebf63', '0xf585649d', 'Format8', 'Unorm'):
            self.assertIn(term, gate)
        for term in ('upscaler->', '.width', '.height', '1920', '1080'):
            self.assertNotIn(term, gate)


if __name__ == '__main__':
    unittest.main()
