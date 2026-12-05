"""Exact Semtech LoRa PHY, Time-on-Air, and River Propagation Model (915 MHz & 433 MHz)."""

from __future__ import annotations
import math
import random
from dataclasses import dataclass


@dataclass(frozen=True)
class LoRaProfile:
    name: str
    freq_mhz: float
    bw_khz: int
    sf: int
    cr_denom: int = 5
    tx_power_dbm: float = 14.0
    chip: str = "SX1262"  # "SX1262" (Heltec V3/V4) or "SX127x" (Heltec V2 / RA-02 433)
    preamble_symbols: int = 8
    explicit_header: bool = True
    crc_enabled: bool = True

    def sensitivity_dbm(self) -> float:
        # Baseline sensitivities @ BW 125 kHz from Semtech SX1262 / SX1276 datasheets
        base_125 = {
            7: -123.0,
            8: -126.0,
            9: -129.0,
            10: -132.0,
            11: -134.5,
            12: -137.0,
        }[self.sf]
        # Each doubling of BW adds +3 dB thermal noise floor (500 kHz => +6 dB)
        bw_penalty = 3.0 * math.log2(self.bw_khz / 125.0)
        # SX1262 boosted RX gain gives ~1.5 dB advantage over SX127x
        chip_bonus = -1.5 if self.chip == "SX1262" else 0.0
        return base_125 + bw_penalty + chip_bonus

    def min_snr_db(self) -> float:
        return {7: -7.5, 8: -10.0, 9: -12.5, 10: -15.0, 11: -17.5, 12: -20.0}[self.sf]


def lora_time_on_air_s(profile: LoRaProfile, payload_bytes: int) -> float:
    t_sym_ms = (2**profile.sf) / (profile.bw_khz)  # since kHz = symbols/ms
    de = 1 if t_sym_ms >= 16.0 else 0
    ih = 0 if profile.explicit_header else 1
    crc = 1 if profile.crc_enabled else 0
    cr = profile.cr_denom - 4

    num = 8 * payload_bytes - 4 * profile.sf + 28 + 16 * crc - 20 * ih
    den = 4 * (profile.sf - 2 * de)
    payload_sym = 8 + max(math.ceil(num / den) * (cr + 4), 0)
    total_ms = (profile.preamble_symbols + 4.25 + payload_sym) * t_sym_ms
    return total_ms / 1000.0


def river_link_metrics(
    distance_m: float,
    profile: LoRaProfile,
    rng: random.Random,
    path_loss_exp: float = 2.95,
    shadow_sigma_db: float = 3.5,
) -> tuple[float, float, float]:
    """Compute (rssi_dbm, snr_db, packet_delivery_prob) over an Amazon river channel."""
    d = max(distance_m, 5.0)
    # Free-space path loss at d0 = 1 m: FSPL(1m) = 20*log10(f_MHz) - 27.55
    pl_1m = 20.0 * math.log10(profile.freq_mhz) - 27.55
    shadow = rng.gauss(0.0, shadow_sigma_db)
    # Typical 2 dBi whip antenna on each boat, minus 1.5 dB cable/balun loss
    antenna_net_db = 2.5
    rssi = profile.tx_power_dbm + antenna_net_db - (pl_1m + 10.0 * path_loss_exp * math.log10(d) + shadow)

    # Thermal noise floor: -174 dBm/Hz + 10*log10(BW_Hz) + NF (6 dB)
    noise_floor = -174.0 + 10.0 * math.log10(profile.bw_khz * 1000.0) + 6.0
    snr = rssi - noise_floor

    margin_db = min(rssi - profile.sensitivity_dbm(), snr - profile.min_snr_db())
    if margin_db < -3.0:
        pdr = 0.0
    elif margin_db > 6.0:
        pdr = 0.995
    else:
        # Smooth logistic transition around sensitivity knee
        pdr = 1.0 / (1.0 + math.exp(-1.1 * margin_db))
    return rssi, snr, pdr
