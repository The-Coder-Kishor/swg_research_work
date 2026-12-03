#!/usr/bin/env python3
"""RapidWright <-> FPGA Interchange helpers for the DREAMPlaceFPGA experiment.

Usage (run with ~/tools/rapidwright_venv/bin/python3, Vivado on PATH so RapidWright can write a readable EDIF):
  rw_if.py device  <part> <out.device> [--skip-routing]    # DeviceResources for DREAMPlaceFPGA (large file)
  rw_if.py netlist <in.dcp> <out_dir>                      # flat IF logical netlist + cell-type / macro audit
  rw_if.py phys2dcp <in.netlist> <in.phys> <in.xdc> <out.dcp> [--ooc]

`netlist` writes <out_dir>/design.netlist (flattened: DREAMPlaceFPGA's IF reader treats every instance in every
cell as a leaf, so a hierarchical netlist cannot be read), <out_dir>/audit.txt with the leaf primitive histogram
split into what DREAMPlaceFPGA's PlaceDB::add_bookshelf_node() accepts and what it drops, plus carry / DSP / BRAM
cascade counts (relative-placement macros DREAMPlaceFPGA does not model).
"""
import os
import sys
from collections import Counter

import rapidwright  # noqa: F401  (starts the JVM)
from com.xilinx.rapidwright.design import Design
from com.xilinx.rapidwright.device import Device
from com.xilinx.rapidwright.edif import EDIFTools
from com.xilinx.rapidwright.interchange import DeviceResourcesWriter, LogNetlistWriter

# what DREAMPlaceFPGA (rachelselinar/DREAMPlaceFPGA@main, PlaceDB.cpp add_bookshelf_node) accepts
def dpf_class(t):
    if t == "FDRE":
        return "FF"
    if t in ("LUT1", "LUT2", "LUT3", "LUT4", "LUT5", "LUT6", "LUT6_2", "LUT0", "GND", "VCC"):
        return "LUT"
    if "DSP" in t:
        return "DSP"
    if "RAM" in t:
        return "BRAM(any *RAM*)"  # NB: LUTRAMs (RAM32M16, RAM32X1S..) would be forced onto RAMB36 sites
    if "BUF" in t:
        return "fixed IO/BUF"
    return None


def device(part, out, skip_routing=False):
    # skip_routing: omit wires/nodes (capnp-java cannot allocate the xcu50 node list: "Too many words to allocate").
    # DREAMPlaceFPGA's C++ reader only uses tiles/sites; the python IF writer (enable_if) needs the full file.
    d = Device.getDevice(part)
    from com.xilinx.rapidwright.tests import CodePerfTracker
    DeviceResourcesWriter.writeDeviceResourcesFile(part, d, CodePerfTracker("device", True), out, skip_routing)
    print("wrote", out, os.path.getsize(out) // (1 << 20), "MB")


def netlist(dcp, outdir):
    os.makedirs(outdir, exist_ok=True)
    d = Design.readCheckpoint(dcp)
    n = d.getNetlist()
    print("design", d.getName(), "part", d.getPartName(), flush=True)
    flat = EDIFTools.createFlatNetlist(n, d.getPartName())
    top = flat.getTopCell()
    hist = Counter(str(ci.getCellType().getName()) for ci in top.getCellInsts())
    # macros from the *physical* design (the placed cells): cascades and carry chains
    carry_chain = dsp_casc = bram_casc = 0
    casc_pins_dsp = ("PCOUT", "ACOUT", "BCOUT", "CARRYCASCOUT", "MULTSIGNOUT")
    for net in d.getNets():
        src = net.getSource()
        if src is None:
            continue
        p = str(src.getName())
        st = str(src.getSite().getSiteTypeEnum().name()) if src.getSite() is not None else ""
        if st.startswith("SLICE") and p.startswith("COUT"):
            carry_chain += 1
        elif st.startswith("DSP") and any(p.startswith(c) for c in casc_pins_dsp):
            dsp_casc += 1
        elif st.startswith("RAMB") and ("CAS_OUT" in p or "CASDOUT" in p or "CASOUT" in p):
            bram_casc += 1
    ok, bad = Counter(), Counter()
    for t, c in hist.items():
        (ok if dpf_class(t) else bad)[t] = c
    total = sum(hist.values())
    with open(os.path.join(outdir, "audit.txt"), "w") as f:
        def w(s=""):
            print(s)
            f.write(s + "\n")
        w(f"DCP {dcp}\npart {d.getPartName()}  flat leaf cells {total}  nets {d.getNets().size()}")
        w(f"\naccepted by DREAMPlaceFPGA ({sum(ok.values())} cells):")
        for t, c in ok.most_common():
            w(f"  {t:14s} {c:8d}  -> {dpf_class(t)}")
        w(f"\nNOT accepted (dropped with 'Unknown type component', then the net reader aborts) ({sum(bad.values())} cells,"
          f" {100.0 * sum(bad.values()) / max(total, 1):.1f} %):")
        for t, c in bad.most_common():
            w(f"  {t:14s} {c:8d}")
        lutram = sum(c for t, c in ok.items() if t.startswith("RAM") and not t.startswith("RAMB"))
        w(f"\nLUTRAM primitives misclassified as BRAM: {lutram}")
        w(f"relative-placement macros (not modelled): carry-chain links {carry_chain}, DSP cascade nets {dsp_casc},"
          f" BRAM cascade nets {bram_casc}")
    # IF logical netlist. createFlatNetlist() leaves references the IF enumerator cannot resolve (NPE in
    # LogNetlistWriter.writeAllInstsToNetlistBuilder), so round-trip the flat netlist through an EDIF file first.
    from com.xilinx.rapidwright.edif import EDIFTools as ET
    fe = os.path.join(outdir, "flat.edf")
    flat.exportEDIF(fe)
    flat2 = ET.readEdifFile(fe)
    LogNetlistWriter.writeLogNetlist(flat2, os.path.join(outdir, "design.netlist"))
    os.remove(fe)
    print("wrote", os.path.join(outdir, "design.netlist"))


def phys2dcp(netl, phys, xdc, out, ooc):
    import jpype
    from com.xilinx.rapidwright.interchange import PhysicalNetlistToDcp
    args = [netl, phys, xdc, out] + (["--out_of_context"] if ooc else [])
    PhysicalNetlistToDcp.main(jpype.JArray(jpype.JString)(args))


if __name__ == "__main__":
    a = sys.argv[1:]
    if a and a[0] == "device":
        device(a[1], a[2], "--skip-routing" in a)
    elif a and a[0] == "netlist":
        netlist(a[1], a[2])
    elif a and a[0] == "phys2dcp":
        phys2dcp(a[1], a[2], a[3], a[4], "--ooc" in a)
    else:
        print(__doc__)
        sys.exit(1)
