"""Discrete simulation scenarios for Mobile LoRa/DTN Burst Protocol vs Legacy baselines."""

from __future__ import annotations
import math
import random
from dataclasses import dataclass

from .lora_phy import LoRaProfile, lora_time_on_air_s, river_link_metrics

# Preset hardware profiles matching Kconfig board presets
PROFILE_HELTEC_V4_915_FAST = LoRaProfile("HeltecV4_915_BW500_SF7", 916.7, 500, 7, 5, 17.0, "SX1262")
PROFILE_HELTEC_V4_915_MED = LoRaProfile("HeltecV4_915_BW500_SF8", 916.7, 500, 8, 5, 20.0, "SX1262")
PROFILE_HELTEC_V4_915_ROBUST = LoRaProfile("HeltecV4_915_BW250_SF9", 916.7, 250, 9, 6, 22.0, "SX1262")

PROFILE_RA02_433_WIDE = LoRaProfile("RA02_433_BW500_SF7", 433.92, 500, 7, 5, 14.0, "SX127x")
PROFILE_RA02_433_NARROW = LoRaProfile("RA02_433_BW125_SF7", 433.92, 125, 7, 5, 14.0, "SX127x")
PROFILE_LEGACY_PDF_915 = LoRaProfile("LegacyPDF_915_BW125_SF7", 915.0, 125, 7, 5, 14.0, "SX127x")


@dataclass
class ContactPassResult:
    protocol_name: str
    unique_samples_delivered: int
    useful_kilobytes: float
    packets_sent: int
    duplicate_samples_wasted: int
    airtime_s: float
    contact_duration_s: float


def simulate_mobile_pass(
    protocol: str,
    rel_speed_kmh: float = 50.0,
    lateral_sep_m: float = 120.0,
    initial_backlog_samples: int = 15000,
    already_shared_ratio: float = 0.30,
    fast_profile: LoRaProfile = PROFILE_HELTEC_V4_915_FAST,
    seed: int = 42,
) -> ContactPassResult:
    """Simulate two boats passing each other along a river from x = -1500 m to +1500 m."""
    rng = random.Random(seed)
    v_rel_ms = rel_speed_kmh / 3.6
    x_pos = -1500.0
    x_end = 1500.0
    t_now = 0.0

    shared_samples = int(initial_backlog_samples * already_shared_ratio)
    truly_new_target = initial_backlog_samples - shared_samples

    unique_delivered = 0
    dup_wasted = 0
    pkts_sent = 0
    airtime_s = 0.0
    first_rx_t: float | None = None
    last_rx_t: float = 0.0
    discovered = False
    cursor = 0  # Tracks sequential cursor for legacy/burst

    while x_pos <= x_end and unique_delivered < truly_new_target:
        dist = math.hypot(x_pos, lateral_sep_m)

        if protocol == "legacy_pdf":
            # Legacy PDF: BW125/SF7, 1 JSON record (128B) per packet + HTTP Flask query (75ms) + individual ACK (18B)
            prof = PROFILE_LEGACY_PDF_915
            _, _, pdr = river_link_metrics(dist, prof, rng)
            if not discovered:
                bcn_toa = lora_time_on_air_s(prof, 32)
                if rng.random() < pdr:
                    discovered = True
                    dt = bcn_toa + 0.080  # Flask GET /get_data_for/<id> over Wi-Fi
                else:
                    dt = 2.0  # Beacon retry interval
            else:
                data_toa = lora_time_on_air_s(prof, 128)
                ack_toa = lora_time_on_air_s(prof, 18)
                pkts_sent += 1
                airtime_s += data_toa
                if rng.random() < pdr:
                    pkts_sent += 1
                    airtime_s += ack_toa
                    if rng.random() < pdr:
                        if cursor < shared_samples and rng.random() < 0.25:
                            dup_wasted += 1
                        else:
                            unique_delivered += 1
                            if first_rx_t is None:
                                first_rx_t = t_now
                            last_rx_t = t_now
                        cursor += 1
                    dt = data_toa + ack_toa + 0.065  # HTTP POST /data + Wi-Fi turnaround
                else:
                    dt = data_toa + 0.350  # ACK timeout

        elif protocol == "naive_push_v1":
            # Main v1.0 baseline: 1 compact sample (18B + 11B hdr = 29B) per packet, no inventory, no SACK
            prof = fast_profile
            _, _, pdr = river_link_metrics(dist, prof, rng)
            if not discovered:
                bcn_toa = lora_time_on_air_s(prof, 17)
                if rng.random() < pdr:
                    discovered = True
                    dt = bcn_toa + 0.030
                else:
                    dt = 1.5
            else:
                pkt_toa = lora_time_on_air_s(prof, 29)
                pkts_sent += 1
                airtime_s += pkt_toa
                if rng.random() < pdr:
                    # Without handshake inventory, first shared_samples are sent redundantly!
                    if cursor < shared_samples:
                        dup_wasted += 1
                    else:
                        unique_delivered += 1
                        if first_rx_t is None:
                            first_rx_t = t_now
                        last_rx_t = t_now
                cursor += 1
                if cursor >= initial_backlog_samples:
                    break
                dt = pkt_toa + 0.005

        elif protocol in ("burst_dtn_fixed", "burst_dtn_adr"):
            # Proposed 5-stage protocol:
            # - Discovery + Bloom/Watermark Handshake (eliminates already_shared_ratio!)
            # - 32-pkt Data Burst (255 B each, 31 delta-compressed samples/pkt!)
            # - 1 Bitmap SACK (21 B) confirming all 32 slots at once
            if protocol == "burst_dtn_adr":
                # Probe link with robust profile at long range, switch to fast BW500/SF7 when SNR >= -4 dB
                rssi_f, snr_f, _ = river_link_metrics(dist, fast_profile, rng, shadow_sigma_db=1.5)
                if snr_f >= -4.0 and rssi_f >= -107.0:
                    prof = fast_profile
                elif snr_f >= -10.0:
                    prof = PROFILE_HELTEC_V4_915_MED if fast_profile.freq_mhz > 800 else PROFILE_RA02_433_NARROW
                else:
                    prof = PROFILE_HELTEC_V4_915_ROBUST if fast_profile.freq_mhz > 800 else PROFILE_RA02_433_NARROW
            else:
                prof = fast_profile

            _, _, pdr = river_link_metrics(dist, prof, rng)
            if not discovered:
                disc_prof = (
                    PROFILE_HELTEC_V4_915_ROBUST
                    if (protocol == "burst_dtn_adr" and fast_profile.freq_mhz > 800)
                    else prof
                )
                _, _, disc_pdr = river_link_metrics(dist, disc_prof, rng)
                if rng.random() < disc_pdr:
                    # Beacon (17B) + HS_OFFER (110B) + HS_ACCEPT (110B)
                    hs_time = (
                        lora_time_on_air_s(disc_prof, 17)
                        + 2.0 * lora_time_on_air_s(disc_prof, 110)
                        + 0.015
                    )
                    pkts_sent += 3
                    airtime_s += hs_time
                    if rng.random() < disc_pdr:
                        discovered = True
                    dt = hs_time
                else:
                    dt = 1.0
            else:
                # Plan up to 32 packets of 255B (31 compressed samples per packet!)
                rem_samples = truly_new_target - unique_delivered
                slots = min(32, max(1, math.ceil(rem_samples / 31)))
                pkt_toa = lora_time_on_air_s(prof, 255)
                sack_toa = lora_time_on_air_s(prof, 21)

                rx_slots_ok = 0
                for _ in range(slots):
                    pkts_sent += 1
                    airtime_s += pkt_toa
                    if rng.random() < pdr:
                        rx_slots_ok += 1

                # Receiver replies with 1 Bitmap SACK
                pkts_sent += 1
                airtime_s += sack_toa
                if rx_slots_ok > 0:
                    gained = min(rem_samples, rx_slots_ok * 31)
                    unique_delivered += gained
                    if first_rx_t is None:
                        first_rx_t = t_now
                    last_rx_t = t_now + slots * pkt_toa
                # If SACK missed or link faded completely, drop back to discovery
                if rx_slots_ok == 0:
                    discovered = False
                dt = slots * (pkt_toa + 0.002) + sack_toa + 0.010
        else:
            raise ValueError(f"Unknown protocol {protocol}")

        t_now += dt
        x_pos += v_rel_ms * dt

    contact_span = (last_rx_t - first_rx_t) if first_rx_t is not None else 0.0
    # Useful application equivalent in uncompressed 18B binary records (KB)
    useful_kb = (unique_delivered * 18.0) / 1024.0
    return ContactPassResult(
        protocol_name=protocol,
        unique_samples_delivered=unique_delivered,
        useful_kilobytes=round(useful_kb, 2),
        packets_sent=pkts_sent,
        duplicate_samples_wasted=dup_wasted,
        airtime_s=round(airtime_s, 2),
        contact_duration_s=round(contact_span, 2),
    )


def simulate_port_contention(
    num_boats: int = 8,
    window_s: float = 30.0,
    use_multichannel_cad: bool = True,
    seed: int = 99,
) -> dict:
    """Simulate multiple boats arriving at a river port / confluence with 1 Gateway."""
    rng = random.Random(seed)
    n_channels = 8 if use_multichannel_cad else 1
    slots_total = int(window_s / 3.4)  # Each 32-pkt burst + SACK takes ~3.3s on SF7/BW500
    delivered_bursts = 0
    collisions = 0

    for _ in range(slots_total):
        contenders = [b for b in range(num_boats) if rng.random() < 0.55]
        if not contenders:
            continue
        if not use_multichannel_cad:
            # Aloha without CAD or orthogonal channels: >=2 simultaneous transmitters collide
            if len(contenders) == 1:
                delivered_bursts += 1
            else:
                collisions += len(contenders)
        else:
            # Gateway slot grant + CAD + 8 orthogonal 500 kHz channels in 915-928 MHz
            by_ch: dict[int, list[int]] = {}
            for b in contenders:
                ch = b % n_channels
                by_ch.setdefault(ch, []).append(b)
            for ch_nodes in by_ch.values():
                # CAD detects ongoing preamble with 94% effectiveness; only simultaneous <250us start collides
                if len(ch_nodes) == 1 or rng.random() < 0.92:
                    delivered_bursts += 1
                else:
                    collisions += 1

    return {
        "mode": "CAD + 8 Canais 500kHz + Escalonamento" if use_multichannel_cad else "Canal Único Sem Escalonamento",
        "boats": num_boats,
        "successful_32pkt_bursts": delivered_bursts,
        "samples_offloaded": delivered_bursts * 32 * 31,
        "collisions": collisions,
    }
