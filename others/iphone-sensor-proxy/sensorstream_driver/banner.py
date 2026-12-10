"""
Terminal banner and QR code display for SensorStream driver.

Prints a colored startup banner showing the WiFi address and USB port,
and renders a QR code that the iPhone SensorStream app can scan.
"""

from __future__ import annotations

import logging
import socket
from typing import Optional

logger = logging.getLogger("sensorstream")

try:
    import qrcode  # type: ignore[import-untyped]
    _HAVE_QR = True
except ImportError:
    _HAVE_QR = False


def _get_local_ip() -> str:
    """Discover the non-loopback IPv4 address of this machine."""
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.settimeout(0.1)
        # doesn't actually connect
        s.connect(("10.255.255.255", 1))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        pass

    # Fallback: iterate interfaces
    try:
        import fcntl
        import struct as _struct

        SIOCGIFADDR = 0x8915

        def _get_ip(ifname: str) -> Optional[str]:
            s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            try:
                req = fcntl.ioctl(
                    s.fileno(),
                    SIOCGIFADDR,
                    _struct.pack("256s", ifname[:15].encode()),
                )
                return socket.inet_ntoa(req[20:24])
            except OSError:
                return None
            finally:
                s.close()

        # Prefer en*/wl* interfaces
        for name in ["en0", "en1", "wlan0", "eth0"]:
            ip = _get_ip(name)
            if ip:
                return ip
    except ImportError:
        pass

    return "127.0.0.1"


def _print_qr_terminal(qr_matrix, border: int = 2) -> None:
    """Render a QR code matrix to the terminal using Unicode half-blocks.

    *qr_matrix* is a list of lists of bool (row-major, True = dark).
    """
    size = len(qr_matrix)
    total = size + 2 * border

    def _row(row_idx: int) -> str:
        line = "    "  # left indent
        # top/bottom border
        if row_idx < border or row_idx >= total - border:
            line += "█" * (size + 2 * border)
            return line

        # left border
        line += "█" * border

        r = row_idx - border
        for c in range(size):
            top = qr_matrix[r][c]
            bot = qr_matrix[r + 1][c] if r + 1 < size else False
            if not top and not bot:
                line += "█"
            elif not top and bot:
                line += "▀"
            elif top and not bot:
                line += "▄"
            else:
                line += " "
        # right border
        line += "█" * border
        return line

    print()
    for i in range(total):
        print(_row(i))
    print()


def print_banner(wifi_port: int) -> None:
    """Print a colored startup banner with QR code."""
    BOLD = "\033[1m"
    CYAN = "\033[36m"
    GREEN = "\033[32m"
    DIM = "\033[2m"
    RESET = "\033[0m"

    ip = _get_local_ip()
    wifi_addr = f"{ip}:{wifi_port}"

    print()
    print(f"  {BOLD}{CYAN}╔══════════════════════════════════════╗{RESET}")
    print(f"  {BOLD}{CYAN}║          SensorStream Driver         ║{RESET}")
    print(f"  {BOLD}{CYAN}╚══════════════════════════════════════╝{RESET}")
    print()
    print(f"  {BOLD}{GREEN}WiFi{RESET}  {BOLD}{CYAN}{wifi_addr}{RESET}")
    print()

    if _HAVE_QR:
        print(f"  {DIM}Scan to connect (WiFi):{RESET}")
        try:
            qr = qrcode.QRCode(border=2, box_size=1)
            qr.add_data(wifi_addr)
            qr.make(fit=True)
            _print_qr_terminal(qr.get_matrix())
        except Exception as exc:
            logger.warning("Failed to generate QR code: %s", exc)
    else:
        logger.info("Install 'qrcode' package for QR code display: pip install qrcode")
