"""Run the existing HTTP protocol acceptance against the native SDK service."""
import argparse
import test_http_service_qemu as http


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--qemu', required=True)
    args = parser.parse_args()
    http.WORK = http.ROOT / 'build/developer-sdk/runtime/http-acceptance'
    http.run_case(args.qemu, 'headless', 'enabled')
    serial = http.WORK / 'headless/enabled/bios-e1000.log'
    text = serial.read_text(errors='replace')
    assert '[HTTP-SERVICE] LISTENING 8080' in text
    assert '[FB] READY' not in text
    assert 'SELF TEST FAILED' not in text
    assert 'MEMORY RECLAIM FAILED' not in text
    print('[PASS] Native Windows LLVM service executed under existing supervisor policy and passed HTTP runtime acceptance')


if __name__ == '__main__':
    main()
