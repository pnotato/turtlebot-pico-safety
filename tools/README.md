# Tools

Python tools for the day 1-3 milestone:

- `bbproto.py` — COBS/CRC frame encoding, STATE/STATUS payloads and the 32-byte record layout.
- `bblink.py` — pyserial link to the Pico with a background frame reader.
- `bbtool.py` — CLI: `monitor`, `stream [SECONDS]`, `measure [MINUTES]`.

```sh
pip install -r tools/requirements.txt
python3 tools/bbtool.py /dev/tty.usbmodem* monitor
```

Every byte on the USB port is a framed binary message. Use `bbtool.py monitor` instead of `screen`.
