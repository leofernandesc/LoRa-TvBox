"""Co-Simulation Suite: SimPy + NetworkX + SciPy + Matplotlib driving the REAL C Firmware DLL."""

from __future__ import annotations
import ctypes
import json
import math
from dataclasses import dataclass
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import networkx as nx
import numpy as np
import pandas as pd
import simpy
from scipy import stats

REPO_ROOT = Path(__file__).resolve().parent.parent
DLL_PATH = REPO_ROOT / "build_host" / "lora_dtn_cosim.dll"
OUT_DIR = REPO_ROOT / "docs" / "assets"


class CosimResult(ctypes.Structure):
    _fields_ = [
        ("a_to_b_unique_items", ctypes.c_uint32),
        ("b_to_a_unique_items", ctypes.c_uint32),
        ("urgent_delivered", ctypes.c_uint32),
        ("large_bundle_reassembled", ctypes.c_uint32),
        ("beacons_tx", ctypes.c_uint32),
        ("handshakes_ok", ctypes.c_uint32),
        ("data_pkts_tx", ctypes.c_uint32),
        ("data_pkts_rx", ctypes.c_uint32),
        ("sacks_rx", ctypes.c_uint32),
        ("bloom_saved", ctypes.c_uint32),
        ("adr_switches", ctypes.c_uint32),
        ("gateway_purged", ctypes.c_uint32),
        ("active_remaining_a", ctypes.c_uint32),
    ]


def load_cosim_dll() -> ctypes.CDLL:
    lib = ctypes.CDLL(str(DLL_PATH))
    lib.ltv_cosim_run_encounter.argtypes = [
        ctypes.c_int,                        # board_preset
        ctypes.c_int,                        # allow_wideband_433
        ctypes.c_int,                        # adr_enabled
        ctypes.c_int,                        # b_is_gateway
        ctypes.c_uint32,                     # beacon_interval_ms
        ctypes.c_uint32,                     # chunks_on_a
        ctypes.c_uint32,                     # pre_shared_chunks
        ctypes.c_uint32,                     # chunks_on_b
        ctypes.c_uint32,                     # urgent_on_a
        ctypes.c_uint32,                     # large_msg_bytes
        ctypes.POINTER(ctypes.c_int16),      # rssi_trace
        ctypes.POINTER(ctypes.c_int8),       # snr_trace
        ctypes.POINTER(ctypes.c_uint16),     # loss_trace
        ctypes.c_uint32,                     # num_steps
        ctypes.c_uint32,                     # step_ms
        ctypes.c_uint32,                     # seed
        ctypes.POINTER(CosimResult),         # out_res
    ]
    lib.ltv_cosim_run_encounter.restype = ctypes.c_int
    return lib


def invoke_c_encounter(
    lib: ctypes.CDLL,
    rssi_arr: np.ndarray,
    snr_arr: np.ndarray,
    loss_permille_arr: np.ndarray,
    step_ms: int = 100,
    board_preset: int = 0,
    allow_wideband_433: int = 1,
    adr_enabled: int = 1,
    b_is_gateway: int = 0,
    beacon_interval_ms: int = 2000,
    chunks_on_a: int = 80,
    pre_shared_chunks: int = 16,
    chunks_on_b: int = 20,
    urgent_on_a: int = 2,
    large_msg_bytes: int = 900,
    seed: int = 12345,
) -> CosimResult:
    n = len(rssi_arr)
    c_rssi = np.ascontiguousarray(rssi_arr, dtype=np.int16)
    c_snr = np.ascontiguousarray(snr_arr, dtype=np.int8)
    c_loss = np.ascontiguousarray(loss_permille_arr, dtype=np.uint16)
    res = CosimResult()
    rc = lib.ltv_cosim_run_encounter(
        board_preset,
        allow_wideband_433,
        adr_enabled,
        b_is_gateway,
        beacon_interval_ms,
        chunks_on_a,
        pre_shared_chunks,
        chunks_on_b,
        urgent_on_a,
        large_msg_bytes,
        c_rssi.ctypes.data_as(ctypes.POINTER(ctypes.c_int16)),
        c_snr.ctypes.data_as(ctypes.POINTER(ctypes.c_int8)),
        c_loss.ctypes.data_as(ctypes.POINTER(ctypes.c_uint16)),
        n,
        step_ms,
        seed,
        ctypes.byref(res),
    )
    if rc != 0:
        raise RuntimeError(f"ltv_cosim_run_encounter failed with rc={rc}")
    return res


# ---------------------------------------------------------------------------
# Experiment 1: Contact-Window Duration Sweep (2 s .. 60 s) & Beacon Interval
# ---------------------------------------------------------------------------
def run_contact_duration_sweep(lib: ctypes.CDLL) -> pd.DataFrame:
    durations_s = [2, 4, 6, 8, 10, 15, 20, 30, 45, 60]
    configs = [
        ("Heltec V4 915MHz (BW500, Beacon 1.5s)", 0, 1, 1500, 0),
        ("Heltec V4 915MHz (BW500, Beacon 8.0s)", 0, 1, 8000, 0),
        ("Heltec V4 915MHz (BW500, 15% Loss + SACK)", 0, 1, 1500, 150),
        ("Bancada 433MHz RA-02 (BW125, Beacon 1.5s)", 3, 0, 1500, 0),
    ]
    rows: list[dict] = []
    trials = 12

    for label, preset, wb433, bcn_ms, loss_pm in configs:
        for dur_s in durations_s:
            # Add 1s dead-air padding before & after exact RF contact window
            step_ms = 100
            active_steps = int((dur_s * 1000) // step_ms)
            pad_steps = 10
            total_steps = pad_steps + active_steps + pad_steps

            rssi = np.full(total_steps, -140, dtype=np.int16)
            snr = np.full(total_steps, -22, dtype=np.int8)
            loss = np.full(total_steps, 1000, dtype=np.uint16)

            rssi[pad_steps : pad_steps + active_steps] = -84
            snr[pad_steps : pad_steps + active_steps] = 9
            loss[pad_steps : pad_steps + active_steps] = loss_pm

            samples_ab_list = []
            samples_total_list = []
            urg_ok_list = []
            big_ok_list = []

            for t in range(trials):
                res = invoke_c_encounter(
                    lib,
                    rssi,
                    snr,
                    loss,
                    step_ms=step_ms,
                    board_preset=preset,
                    allow_wideband_433=wb433,
                    adr_enabled=1,
                    beacon_interval_ms=bcn_ms,
                    chunks_on_a=90,
                    pre_shared_chunks=15,
                    chunks_on_b=25,
                    urgent_on_a=2,
                    large_msg_bytes=900,
                    seed=1000 + t * 37 + dur_s,
                )
                # Subtract urgent/frag items to estimate pure telemetry chunks + convert *32 samples
                telem_chunks_ab = max(0, int(res.a_to_b_unique_items) - int(res.urgent_delivered))
                samples_ab = telem_chunks_ab * 32
                samples_ba = int(res.b_to_a_unique_items) * 32
                samples_ab_list.append(samples_ab)
                samples_total_list.append(samples_ab + samples_ba)
                urg_ok_list.append(1.0 if res.urgent_delivered >= 2 else 0.0)
                big_ok_list.append(float(res.large_bundle_reassembled))

            rows.append(
                {
                    "config": label,
                    "contact_s": dur_s,
                    "mean_samples_ab": float(np.mean(samples_ab_list)),
                    "mean_samples_bidir": float(np.mean(samples_total_list)),
                    "p10_samples_bidir": float(np.percentile(samples_total_list, 10)),
                    "p90_samples_bidir": float(np.percentile(samples_total_list, 90)),
                    "urgent_delivery_prob": float(np.mean(urg_ok_list)) * 100.0,
                    "frag900B_delivery_prob": float(np.mean(big_ok_list)) * 100.0,
                }
            )
    return pd.DataFrame(rows)


# ---------------------------------------------------------------------------
# Experiment 2: Realistic Boat Speeds & River Fading Trajectories (SciPy + C)
# ---------------------------------------------------------------------------
def generate_river_trajectory(
    rel_speed_kmh: float,
    cpa_lateral_m: float,
    freq_mhz: float,
    tx_power_dbm: float,
    bw_khz: int,
    path_loss_exp: float,
    shadow_sigma_db: float,
    rng: np.random.Generator,
    half_span_m: float = 1200.0,
    step_ms: int = 100,
) -> tuple[np.ndarray, np.ndarray, np.ndarray, float]:
    v_ms = rel_speed_kmh / 3.6
    total_time_s = (2.0 * half_span_m) / v_ms
    num_steps = max(20, int((total_time_s * 1000.0) / step_ms))
    t_vec = np.linspace(0.0, total_time_s, num_steps)
    x_vec = -half_span_m + v_ms * t_vec
    d_vec = np.hypot(x_vec, cpa_lateral_m)

    pl_1m = 20.0 * math.log10(freq_mhz) - 27.55
    # Correlated AR(1) log-normal shadowing along river banks
    shadow = np.zeros(num_steps)
    rho = 0.85
    innov = stats.norm.rvs(loc=0.0, scale=shadow_sigma_db * math.sqrt(1.0 - rho**2), size=num_steps, random_state=rng)
    for i in range(1, num_steps):
        shadow[i] = rho * shadow[i - 1] + innov[i]

    rssi_f = tx_power_dbm + 2.5 - (pl_1m + 10.0 * path_loss_exp * np.log10(np.maximum(d_vec, 5.0)) + shadow)
    noise_floor = -174.0 + 10.0 * math.log10(bw_khz * 1000.0) + 6.0
    snr_f = rssi_f - noise_floor

    # Sensitivity knee @ SF7/BW500 SX1262 (-118.5 dBm) -> convert margin to packet loss permille
    margin = np.minimum(rssi_f - (-118.5), snr_f - (-7.5))
    pdr = np.where(margin < -4.0, 0.0, np.where(margin > 6.0, 0.992, 1.0 / (1.0 + np.exp(-1.1 * margin))))
    loss_pm = np.clip(np.round((1.0 - pdr) * 1000.0), 0, 1000).astype(np.uint16)

    # Effective contact duration = seconds where RSSI >= -118 dBm
    eff_contact_s = float(np.sum(rssi_f >= -118.0) * (step_ms / 1000.0))
    return (
        np.clip(np.round(rssi_f), -145, -20).astype(np.int16),
        np.clip(np.round(snr_f), -25, 25).astype(np.int8),
        loss_pm,
        eff_contact_s,
    )


def run_boat_speed_monte_carlo(lib: ctypes.CDLL) -> pd.DataFrame:
    scenarios = [
        ("1. Ultrapassagem Rabeta (v_rel=12 km/h)", 12.0, 75.0, 3.45, 3.5),
        ("2. Barco Recreio x Recreio (v_rel=30 km/h)", 30.0, 95.0, 3.50, 4.0),
        ("3. Recreio x Lancha (v_rel=50 km/h)", 50.0, 105.0, 3.55, 4.0),
        ("4. Lancha Expresso x Expresso (v_rel=75 km/h)", 75.0, 110.0, 3.60, 4.5),
        ("5. Expresso em Curva de Igarape (v_rel=85 km/h)", 85.0, 120.0, 3.72, 5.0),
    ]
    rows: list[dict] = []
    trials = 20

    for name, v_kmh, cpa_m, ple, sigma in scenarios:
        rng = np.random.default_rng(int(v_kmh * 100))
        contacts_s = []
        bidir_samples = []
        urgent_rates = []
        frag_rates = []
        bloom_saves = []

        for k in range(trials):
            rssi, snr, loss, eff_s = generate_river_trajectory(
                v_kmh, cpa_m, 916.7, 14.0, 500, ple, sigma, rng, half_span_m=600.0, step_ms=100
            )
            res = invoke_c_encounter(
                lib,
                rssi,
                snr,
                loss,
                step_ms=100,
                board_preset=0,
                adr_enabled=1,
                beacon_interval_ms=1800,
                chunks_on_a=90,
                pre_shared_chunks=20,
                chunks_on_b=35,
                urgent_on_a=2,
                large_msg_bytes=900,
                seed=5000 + k * 97,
            )
            contacts_s.append(eff_s)
            telem_a = max(0, int(res.a_to_b_unique_items) - int(res.urgent_delivered))
            tot_samp = (telem_a + int(res.b_to_a_unique_items)) * 32
            bidir_samples.append(tot_samp)
            urgent_rates.append(1.0 if res.urgent_delivered >= 2 else 0.0)
            frag_rates.append(float(res.large_bundle_reassembled))
            bloom_saves.append(int(res.bloom_saved))

        rows.append(
            {
                "scenario": name,
                "v_rel_kmh": v_kmh,
                "mean_contact_window_s": round(float(np.mean(contacts_s)), 1),
                "mean_samples_exchanged": int(round(float(np.mean(bidir_samples)))),
                "mean_useful_kb": round((float(np.mean(bidir_samples)) * 18.0) / 1024.0, 1),
                "p10_samples": int(round(float(np.percentile(bidir_samples, 10)))),
                "p90_samples": int(round(float(np.percentile(bidir_samples, 90)))),
                "urgent_p0_ok_pct": round(float(np.mean(urgent_rates)) * 100.0, 1),
                "frag_900B_ok_pct": round(float(np.mean(frag_rates)) * 100.0, 1),
                "mean_bloom_saved_pkts": round(float(np.mean(bloom_saves)), 1),
            }
        )
    return pd.DataFrame(rows)


# ---------------------------------------------------------------------------
# Experiment 3: SimPy + NetworkX 6-Hour Multi-Hop River Basin DTN Simulation
# ---------------------------------------------------------------------------
@dataclass
class SimBundle:
    bundle_id: str
    origin_boat: str
    created_min: float
    samples_count: int = 32


def run_simpy_river_basin_network(lib: ctypes.CDLL, sim_minutes: float = 360.0) -> dict:
    """Discrete-event simulation in SimPy over a NetworkX river topology:
    Remote riverine communities -> Tributaries -> Main River -> 2 Gateways (Manaus & Manacapuru)."""
    G = nx.Graph()
    edges = [
        ("Comunidade_Igapo", "Foz_Igarape", 14.0),
        ("Comunidade_Lago", "Foz_Igarape", 11.0),
        ("Foz_Igarape", "Calha_Solimoes", 22.0),
        ("Calha_Solimoes", "Porto_Manacapuru_GW", 18.0),
        ("Calha_Solimoes", "Encontro_Aguas", 28.0),
        ("Encontro_Aguas", "Porto_Manaus_GW", 15.0),
    ]
    for u, v, dist_km in edges:
        G.add_edge(u, v, dist_km=dist_km)

    gateways = {"Porto_Manacapuru_GW", "Porto_Manaus_GW"}
    rng = np.random.default_rng(2026)

    env = simpy.Environment()
    boat_buffers: dict[str, dict[str, SimBundle]] = {}
    delivered_to_gw: dict[str, tuple[float, int]] = {}  # bundle_id -> (latency_min, hops)
    bundle_hops: dict[str, dict[str, int]] = {}         # boat -> {bundle_id: hops}
    gw_purges = 0
    boat_encounters = 0
    gw_encounters = 0

    routes = {
        "Rabeta_01": (["Comunidade_Igapo", "Foz_Igarape"], 16.0),
        "Rabeta_02": (["Comunidade_Lago", "Foz_Igarape"], 18.0),
        "Rabeta_03": (["Comunidade_Igapo", "Foz_Igarape", "Calha_Solimoes"], 20.0),
        "Recreio_01": (["Foz_Igarape", "Calha_Solimoes", "Porto_Manacapuru_GW"], 24.0),
        "Recreio_02": (["Foz_Igarape", "Calha_Solimoes", "Encontro_Aguas", "Porto_Manaus_GW"], 26.0),
        "Lancha_Expresso_01": (["Calha_Solimoes", "Encontro_Aguas", "Porto_Manaus_GW"], 52.0),
        "Lancha_Expresso_02": (["Foz_Igarape", "Calha_Solimoes", "Porto_Manacapuru_GW"], 48.0),
    }

    boat_location: dict[str, str] = {}
    boat_speed: dict[str, float] = {}
    for b, (wp, spd) in routes.items():
        boat_buffers[b] = {}
        bundle_hops[b] = {}
        boat_location[b] = wp[0]
        boat_speed[b] = spd

    total_generated = 0

    def sensor_generator_proc(boat_name: str):
        nonlocal total_generated
        seq = 1
        while True:
            # Every 16 minutes of navigation = 32 sensor readings @ 30s packed into 1 Chunk!
            yield env.timeout(16.0)
            bid = f"{boat_name}#{seq}"
            seq += 1
            total_generated += 1
            boat_buffers[boat_name][bid] = SimBundle(bid, boat_name, env.now, 32)
            bundle_hops[boat_name][bid] = 0

    def execute_c_backed_transfer(mover: str, place: str):
        nonlocal gw_purges, boat_encounters, gw_encounters
        if place in gateways:
            pending = list(boat_buffers[mover].values())
            if not pending:
                return
            gw_encounters += 1
            # Port docking window = 25s; invoke real C firmware encounter against Gateway!
            steps = 250
            rssi = np.full(steps, -80, dtype=np.int16)
            snr = np.full(steps, 10, dtype=np.int8)
            loss = np.full(steps, 20, dtype=np.uint16)
            res = invoke_c_encounter(
                lib,
                rssi,
                snr,
                loss,
                step_ms=100,
                board_preset=0,
                b_is_gateway=1,
                beacon_interval_ms=1500,
                chunks_on_a=min(len(pending), 95),
                pre_shared_chunks=0,
                chunks_on_b=0,
                urgent_on_a=0,
                large_msg_bytes=0,
                seed=int(env.now * 100) + len(pending),
            )
            offloaded_cnt = min(len(pending), int(res.gateway_purged))
            for bdl in pending[:offloaded_cnt]:
                hops = bundle_hops[mover].get(bdl.bundle_id, 0) + 1
                if bdl.bundle_id not in delivered_to_gw:
                    delivered_to_gw[bdl.bundle_id] = (env.now - bdl.created_min, hops)
                del boat_buffers[mover][bdl.bundle_id]
                gw_purges += 1
            return

        # Check opportunistic encounters with any other boat at the same waypoint/segment
        peers = [p for p, loc in boat_location.items() if p != mover and loc == place]
        for peer in peers:
            set_a = set(boat_buffers[mover].keys())
            set_b = set(boat_buffers[peer].keys())
            only_a = list(set_a - set_b)
            only_b = list(set_b - set_a)
            shared = len(set_a & set_b)
            if not only_a and not only_b:
                continue

            boat_encounters += 1
            v_rel = boat_speed[mover] + boat_speed[peer]
            rssi, snr, loss, _ = generate_river_trajectory(
                v_rel, 95.0, 916.7, 17.0, 500, 2.95, 3.5, rng, half_span_m=800.0, step_ms=100
            )
            res = invoke_c_encounter(
                lib,
                rssi,
                snr,
                loss,
                step_ms=100,
                board_preset=0,
                b_is_gateway=0,
                beacon_interval_ms=1500,
                chunks_on_a=min(len(only_a) + shared, 95),
                pre_shared_chunks=min(shared, 40),
                chunks_on_b=min(len(only_b), 60),
                urgent_on_a=0,
                large_msg_bytes=0,
                seed=int(env.now * 1000) + boat_encounters,
            )
            # Replicate up to C-confirmed items A -> B and B -> A (Store-Carry-Forward!)
            for bid in only_a[: int(res.a_to_b_unique_items)]:
                boat_buffers[peer][bid] = boat_buffers[mover][bid]
                bundle_hops[peer][bid] = bundle_hops[mover].get(bid, 0) + 1
            for bid in only_b[: int(res.b_to_a_unique_items)]:
                boat_buffers[mover][bid] = boat_buffers[peer][bid]
                bundle_hops[mover][bid] = bundle_hops[peer].get(bid, 0) + 1

    def boat_navigation_proc(boat_name: str, waypoints: list[str], speed_kmh: float):
        idx = 0
        direction = 1
        while True:
            nxt = idx + direction
            if nxt >= len(waypoints) or nxt < 0:
                direction *= -1
                nxt = idx + direction
            u, v = waypoints[idx], waypoints[nxt]
            dist_km = G[u][v]["dist_km"]
            travel_min = (dist_km / speed_kmh) * 60.0
            boat_location[boat_name] = f"transit:{min(u,v)}--{max(u,v)}"
            # Mid-river pass check
            yield env.timeout(travel_min * 0.5)
            execute_c_backed_transfer(boat_name, boat_location[boat_name])
            yield env.timeout(travel_min * 0.5)
            idx = nxt
            boat_location[boat_name] = waypoints[idx]
            execute_c_backed_transfer(boat_name, waypoints[idx])
            yield env.timeout(3.0)  # Short stop at community / port

    for b, (wp, spd) in routes.items():
        env.process(sensor_generator_proc(b))
        env.process(boat_navigation_proc(b, wp, spd))

    # Seed initial remote community data at t = 0
    for b in ("Rabeta_01", "Rabeta_02", "Rabeta_03"):
        for s in range(6):
            bid = f"{b}#init{s}"
            total_generated += 1
            boat_buffers[b][bid] = SimBundle(bid, b, 0.0, 32)
            bundle_hops[b][bid] = 0

    env.run(until=sim_minutes)

    latencies = [v[0] for v in delivered_to_gw.values()]
    hops_list = [v[1] for v in delivered_to_gw.values()]
    remote_rabeta_gen = [
        bid for bid in list(delivered_to_gw.keys()) if bid.startswith("Rabeta_")
    ]
    return {
        "sim_hours": sim_minutes / 60.0,
        "boats_count": len(routes),
        "gateways_count": len(gateways),
        "total_chunks_generated": total_generated,
        "total_samples_generated": total_generated * 32,
        "chunks_delivered_to_gateway": len(delivered_to_gw),
        "samples_delivered_to_gateway": len(delivered_to_gw) * 32,
        "delivery_ratio_pct": round((len(delivered_to_gw) / max(1, total_generated)) * 100.0, 1),
        "remote_rabeta_chunks_delivered_multihop": len(remote_rabeta_gen),
        "boat_to_boat_encounters": boat_encounters,
        "gateway_offload_sessions": gw_encounters,
        "gateway_custody_purges": gw_purges,
        "median_latency_min": round(float(np.median(latencies)), 1) if latencies else 0.0,
        "p90_latency_min": round(float(np.percentile(latencies, 90)), 1) if latencies else 0.0,
        "mean_hops": round(float(np.mean(hops_list)), 2) if hops_list else 0.0,
        "max_hops": int(max(hops_list)) if hops_list else 0,
    }


def generate_plots(df_sweep: pd.DataFrame, df_speed: pd.DataFrame) -> tuple[Path, Path]:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    plt.style.use("seaborn-v0_8-whitegrid")

    # Chart 1: Contact Duration Sweep (2s .. 60s)
    fig, (ax1, ax2) = plt.subplots(1, 2, figsize=(13.5, 5.2), dpi=160)
    palette = ["#0b6efd", "#dc3545", "#198754", "#fd7e14"]
    markers = ["o", "s", "^", "D"]

    for idx, (cfg_name, grp) in enumerate(df_sweep.groupby("config", sort=False)):
        ax1.plot(
            grp["contact_s"],
            grp["mean_samples_bidir"],
            marker=markers[idx % len(markers)],
            linewidth=2.2,
            color=palette[idx % len(palette)],
            label=cfg_name,
        )
        ax1.fill_between(
            grp["contact_s"],
            grp["p10_samples_bidir"],
            grp["p90_samples_bidir"],
            color=palette[idx % len(palette)],
            alpha=0.12,
        )

    ax1.set_title("Volume Transferido no Codigo C vs. Tempo de Contato", fontsize=12, fontweight="bold")
    ax1.set_xlabel("Janela Efetiva de Contato RF entre Barcos (segundos)", fontsize=10.5)
    ax1.set_ylabel("Amostras Ambientais + GPS Trocadas (A<->B)", fontsize=10.5)
    ax1.legend(fontsize=8.5, loc="lower right")

    v4_fast = df_sweep[df_sweep["config"] == "Heltec V4 915MHz (BW500, Beacon 1.5s)"]
    v4_slow_bcn = df_sweep[df_sweep["config"] == "Heltec V4 915MHz (BW500, Beacon 8.0s)"]
    ax2.plot(
        v4_fast["contact_s"],
        v4_fast["urgent_delivery_prob"],
        "o-",
        linewidth=2.2,
        color="#0b6efd",
        label="Alerta Urgente P0 (Beacon 1.5s)",
    )
    ax2.plot(
        v4_slow_bcn["contact_s"],
        v4_slow_bcn["urgent_delivery_prob"],
        "s--",
        linewidth=2.2,
        color="#dc3545",
        label="Alerta Urgente P0 (Beacon 8.0s)",
    )
    ax2.plot(
        v4_fast["contact_s"],
        v4_fast["frag900B_delivery_prob"],
        "^-",
        linewidth=2.0,
        color="#198754",
        label="Relatorio Fragmentado 900B (4 frags, Beacon 1.5s)",
    )
    ax2.set_title("Probabilidade de Entrega em Contatos Curtos", fontsize=12, fontweight="bold")
    ax2.set_xlabel("Janela Efetiva de Contato RF (segundos)", fontsize=10.5)
    ax2.set_ylabel("Taxa de Sucesso (%)", fontsize=10.5)
    ax2.set_ylim(-5, 105)
    ax2.legend(fontsize=8.5, loc="lower right")

    fig.tight_layout()
    p1 = OUT_DIR / "sim_contact_window_sweep.png"
    fig.savefig(p1)
    plt.close(fig)

    # Chart 2: Boat Speed Scenarios (Contact Window vs Samples Exchanged)
    fig2, ax = plt.subplots(figsize=(10.5, 5.2), dpi=160)
    y_pos = np.arange(len(df_speed))
    bars = ax.barh(
        y_pos,
        df_speed["mean_samples_exchanged"],
        color=["#198754", "#0d6efd", "#0dcaf0", "#ffc107", "#fd7e14"],
        edgecolor="#222222",
        height=0.58,
    )
    ax.set_yticks(y_pos)
    ax.set_yticklabels(df_speed["scenario"], fontsize=9.8)
    ax.invert_yaxis()
    ax.set_xlabel("Media de Amostras Unicas Trocadas no Cruzamento (Codigo C + SimPy)", fontsize=10.5)
    ax.set_title(
        "Desempenho por Perfil de Embarcacao Amazonica (Heltec LoRa V4 915MHz BW500 SF7)",
        fontsize=11.8,
        fontweight="bold",
    )
    for bar, (_, row) in zip(bars, df_speed.iterrows()):
        w = bar.get_width()
        ax.text(
            w + 45,
            bar.get_y() + bar.get_height() / 2.0,
            f"{int(w)} amostras ({row['mean_useful_kb']} KB) | janela ~{row['mean_contact_window_s']}s",
            va="center",
            fontsize=8.8,
            fontweight="bold",
        )
    ax.set_xlim(0, float(df_speed["mean_samples_exchanged"].max()) * 1.62)
    fig2.tight_layout()
    p2 = OUT_DIR / "sim_boat_speeds_amazon.png"
    fig2.savefig(p2)
    plt.close(fig2)
    return p1, p2


def main() -> None:
    lib = load_cosim_dll()
    print(">>> [1/3] Rodando Varredura de Janela de Contato (2s a 60s) no Codigo C Real...")
    df_sweep = run_contact_duration_sweep(lib)
    print(df_sweep.to_string(index=False))

    print("\n>>> [2/3] Rodando Monte Carlo de Velocidades de Barcos (SciPy Fading + Codigo C)...")
    df_speed = run_boat_speed_monte_carlo(lib)
    print(df_speed.to_string(index=False))

    print("\n>>> [3/3] Rodando Rede Fluvial Multi-Salto de 6 Horas (SimPy + NetworkX + Codigo C)...")
    basin_stats = run_simpy_river_basin_network(lib, sim_minutes=360.0)
    print(json.dumps(basin_stats, indent=2))

    p1, p2 = generate_plots(df_sweep, df_speed)
    summary_json = OUT_DIR / "cosim_results.json"
    summary_json.write_text(
        json.dumps(
            {
                "sweep": df_sweep.to_dict(orient="records"),
                "boat_speeds": df_speed.to_dict(orient="records"),
                "river_basin_6h": basin_stats,
            },
            indent=2,
        ),
        encoding="utf-8",
    )
    print(f"\nGraficos e JSON salvos em:\n  - {p1}\n  - {p2}\n  - {summary_json}")


if __name__ == "__main__":
    main()
