"""Execute all LoRa-TvBox DTN network simulation benchmarks and print comparative tables."""

from __future__ import annotations
from .dtn_sim import (
    PROFILE_HELTEC_V4_915_FAST,
    PROFILE_RA02_433_NARROW,
    PROFILE_RA02_433_WIDE,
    simulate_mobile_pass,
    simulate_port_contention,
)
from .lora_phy import lora_time_on_air_s


def main() -> None:
    print("=" * 86)
    print(" 1. FISICA LORA: TIME-ON-AIR DE PACOTE CHEIO (255 BYTES)")
    print("=" * 86)
    for prof in (PROFILE_HELTEC_V4_915_FAST, PROFILE_RA02_433_WIDE, PROFILE_RA02_433_NARROW):
        toa_ms = lora_time_on_air_s(prof, 255) * 1000.0
        print(
            f"  - {prof.name:<26} | {prof.freq_mhz:6.2f} MHz | BW {prof.bw_khz:3d} kHz | "
            f"SF{prof.sf} | Sens={prof.sensitivity_dbm():6.1f} dBm | ToA(255B) = {toa_ms:6.2f} ms"
        )

    print("\n" + "=" * 86)
    print(" 2. CRUZAMENTO FRONTAL NO RIO (v_rel = 50 km/h, acervo TV Box = 15.000 amostras, 30% comum)")
    print("=" * 86)
    print(f"{'Protocolo':<22} | {'Amostras Novas':>14} | {'KB Uteis':>9} | {'Duplicatas':>10} | {'Pkts RF':>8} | {'Janela Ativa':>12}")
    print("-" * 86)
    for proto in ("legacy_pdf", "naive_push_v1", "burst_dtn_fixed", "burst_dtn_adr"):
        res = simulate_mobile_pass(proto, rel_speed_kmh=50.0, lateral_sep_m=120.0, seed=42)
        print(
            f"{res.protocol_name:<22} | {res.unique_samples_delivered:>14d} | "
            f"{res.useful_kilobytes:>8.2f}K | {res.duplicate_samples_wasted:>10d} | "
            f"{res.packets_sent:>8d} | {res.contact_duration_s:>10.1f} s"
        )

    print("\n" + "=" * 86)
    print(" 3. COMPARATIVO BANCADA 433 MHz (RA-02) vs PRODUCAO 915 MHz (HELTEC LORA V4)")
    print("=" * 86)
    for label, prof in (
        ("Heltec V4 915MHz (BW500/SF7)", PROFILE_HELTEC_V4_915_FAST),
        ("Bancada 433MHz (BW500/SF7)", PROFILE_RA02_433_WIDE),
        ("Bancada 433MHz (BW125/SF7)", PROFILE_RA02_433_NARROW),
    ):
        res = simulate_mobile_pass("burst_dtn_fixed", rel_speed_kmh=40.0, fast_profile=prof, seed=7)
        print(
            f"  - {label:<30}: {res.unique_samples_delivered:4d} amostras unicas "
            f"({res.useful_kilobytes:5.2f} KB) em {res.airtime_s:5.2f} s de tempo no ar"
        )

    print("\n" + "=" * 86)
    print(" 4. PORTO / ENCONTRO DE 8 BARCOS + 1 GATEWAY (JANELA DE 30 s)")
    print("=" * 86)
    for cad_mode in (False, True):
        st = simulate_port_contention(num_boats=8, window_s=30.0, use_multichannel_cad=cad_mode)
        print(
            f"  - {st['mode']:<38}: {st['successful_32pkt_bursts']:2d} rajadas entregues "
            f"({st['samples_offloaded']:5d} amostras) | {st['collisions']:2d} colisoes"
        )


if __name__ == "__main__":
    main()
