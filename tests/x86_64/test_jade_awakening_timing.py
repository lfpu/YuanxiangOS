"""Compare ordinary static and animated boot using identical QEMU settings."""
import argparse
import json
import statistics
import tempfile
from pathlib import Path
import test_jade_awakening_qemu as motion


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    parser.add_argument('--work', required=True, type=Path)
    parser.add_argument('--baseline', required=True, type=Path)
    parser.add_argument('--rounds', type=int, default=3)
    args = parser.parse_args()
    work = args.work.resolve()
    baseline = args.baseline.resolve()
    animated = work / 'desktop.iso'
    assert baseline.is_file() and animated.is_file()
    assert args.rounds > 0
    results = []
    for index in range(args.rounds):
        for label, iso in (('baseline', baseline), ('motion', animated)):
            directory = Path(tempfile.mkdtemp(prefix=f'{label}-timing-{index}-', dir=work))
            observation = motion.run_case(args.qemu, iso, directory, 'max')
            results.append({
                'round': index + 1,
                'label': label,
                'ms': observation['observed_boot_to_ready_ms'],
                'fade': observation['background_motion_observed'],
                'rise': observation['jade_rise_observed'],
                'desktop_ready': observation['desktop_ready'],
                'evidence': str(directory),
            })
    baseline_times = [r['ms'] for r in results if r['label'] == 'baseline']
    motion_times = [r['ms'] for r in results if r['label'] == 'motion']
    assert all(isinstance(t, int) and t > 0 for t in baseline_times + motion_times)
    baseline_median = statistics.median(baseline_times)
    motion_median = statistics.median(motion_times)
    summary = {
        'baseline_median_ms': baseline_median,
        'motion_median_ms': motion_median,
        'median_difference_ms': motion_median - baseline_median,
        'median_difference_percent': round((motion_median / baseline_median - 1) * 100, 2),
        'motion_passed': sum(r['fade'] and r['rise'] for r in results if r['label'] == 'motion'),
        'motion_total': args.rounds,
        'runs': results,
    }
    (work / 'timing-comparison.json').write_text(json.dumps(summary, indent=2), encoding='utf-8')
    print(json.dumps(summary, indent=2))
    assert all(r['desktop_ready'] for r in results)
    assert summary['motion_passed'] == args.rounds, 'Native motion acceptance failed'
    assert not any(r['fade'] and r['rise'] for r in results if r['label'] == 'baseline'), 'Static negative control failed'
    print('PASS: repeatable native motion and static negative control')
    print('Timing results are host observations, including QMP capture overhead.')


if __name__ == '__main__':
    main()
