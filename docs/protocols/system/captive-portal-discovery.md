# Captive Portal Discovery

Status: Implemented SoftAP DNS + captive HTTP interception; cross-platform automatic sign-on matrix remains open.  
Source: `src/captive_dns_codec.{h,cpp}`, `src/portal_service.cpp`.  
Tests: `test/cases/captive_dns_cases.inc`.

## Scope

Covers automatic phone discovery of Ble(e)p's temporary open setup AP
(`Bleep-Setup-XXXXX` at `192.168.4.1/24`). Does not cover the later LAN
station-mode Portal (`http://<lan-ip>` / best-effort `http://bleep.local`), which
redirects unknown paths to `/` instead of intercepting captive probes.

## Discovery & Probe Flow

1. Operator opens **Portal** on the panel; Ble(e)p scans nearby Wi-Fi networks first, configures SoftAP `192.168.4.1/24`, waits a 50 ms settle window, and binds HTTP port 80 on all Portal-owned interfaces (avoiding Arduino `WebServer` silent `bind()` failures).
2. Phone joins `Bleep-Setup-XXXXX` and receives DHCP lease + DNS server (`192.168.4.1`).
3. **DNS responder (`captive_dns_codec`):**
   - Bounded to `kMaxRequestSize = 512` bytes (`kMaxResponseSize = 512`).
   - Accepts single-question queries even when an EDNS `OPT` additional record is present (discarding the additional section after parsing the question; Arduino's stock `DNSServer` drops EDNS queries).
   - Answers `A`/`IN` queries with `192.168.4.1`; returns a valid empty `NOERROR` response for unsupported types (e.g. `AAAA`) so clients do not stall waiting for timeouts.
4. **HTTP captive interception (`portal_service.cpp`):**
   - While AP-bound, `GET` requests to `/generate_204`, `/gen_204`, `/hotspot-detect.html`, `/library/test/success.html`, `/connecttest.txt`, `/ncsi.txt`, and unknown `GET` paths return HTTP `200` with the non-empty Portal HTML page (and `Cache-Control: no-store`, `X-Frame-Options: DENY`).
   - Phone OS classifies the non-empty `200` as a captive network and opens its sign-on sheet. (Legacy interception is used because the bundled framework does not expose DHCP Option 114 / RFC 8910.)

## Open Verification Gates

- Verify automatic sign-on, asset loading, `http://192.168.4.1` fallback, and clean AP teardown after **Finish & Exit** across explicitly recorded iOS and Android OS versions (forget the `Bleep-Setup-XXXXX` SSID between trials so OS captive caching does not mask regressions).
