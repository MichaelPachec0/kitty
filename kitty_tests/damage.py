#!/usr/bin/env python
# License: GPLv3

from kitty.fast_data_types import test_damage_list, test_damage_rows

from .base import BaseTest


class TestDamage(BaseTest):

    def test_damage_list_merges_adjacent_rows(self):
        full, reason, rects = test_damage_list(800, 600, [(0, 0, 800, 20), (0, 20, 800, 20), (0, 60, 800, 20)])
        self.assertFalse(full)
        self.assertEqual(rects, [(0, 0, 800, 40), (0, 60, 800, 20)])

    def test_damage_list_clips_to_framebuffer(self):
        full, reason, rects = test_damage_list(100, 100, [(-10, 90, 50, 30), (200, 0, 10, 10)])
        self.assertFalse(full)
        self.assertEqual(rects, [(0, 90, 40, 10)])

    def test_damage_list_caps_rect_count(self):
        many = [(0, i * 40, 10, 10) for i in range(40)]
        full, reason, rects = test_damage_list(1000, 2000, many)
        self.assertTrue(full)
        self.assertEqual(reason, 'too many rects')
        self.assertEqual(rects, [])

    def test_damage_list_overlap_merge_same_column(self):
        full, reason, rects = test_damage_list(800, 600, [(10, 10, 100, 30), (10, 30, 100, 30)])
        self.assertEqual(rects, [(10, 10, 100, 50)])

    def test_damage_rows_detects_changes(self):
        before = [b'aaaa', b'bbbb', b'cccc']
        after = [b'aaaa', b'bbbX', b'cccc']
        self.assertEqual(test_damage_rows(before, after), [1])

    def test_damage_rows_resize_dirties_everything(self):
        self.assertEqual(test_damage_rows([b'a', b'b'], [b'a', b'b', b'c']), [0, 1, 2])

    def test_damage_rows_blank(self):
        self.assertEqual(test_damage_rows([None, b'x'], [None, None]), [1])

    def test_damage_tracking_option(self):
        from kitty.options.parse import create_result_dict, parse_conf_item
        for value in ('yes', 'no', 'log'):
            ans = create_result_dict()
            self.assertTrue(parse_conf_item('damage_tracking', value, ans))
            self.assertEqual(ans['damage_tracking'], value)
        from kitty.options.types import defaults
        self.assertEqual(defaults.damage_tracking, 'yes')
