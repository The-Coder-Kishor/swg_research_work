[cs2401.02@rce rtl]$ for P in 25 75; do echo "## P=$P"; grep -E "CLB LUTs|CLB Registers|Slice LUTs|Slice Registers" syn_p$P/util_route.rpt | head -4; grep -E "WNS|Design Timing Summary" -A4 syn_p$P/timing_route.rpt | head -12; done
## P=25
| CLB LUTs                | 1436 |     0 |          0 |    871680 |  0.16 |
| CLB Registers           |  622 |     0 |          0 |   1743360 |  0.04 |
| CLB Registers                              |  622 |     0 |          0 |   1743360 |  0.04 |
| CLB LUTs                   | 1436 |    0 |   0.33 |   0.00 |
| Design Timing Summary
| ---------------------
------------------------------------------------------------------------------------------------

    WNS(ns)      TNS(ns)  TNS Failing Endpoints  TNS Total Endpoints      WHS(ns)      THS(ns)  THS Failing Endpoints  THS Total Endpoints     WPWS(ns)     TPWS(ns)  TPWS Failing Endpoints  TPWS Total Endpoints  
    -------      -------  ---------------------  -------------------      -------      -------  ---------------------  -------------------     --------     --------  ----------------------  --------------------  
      1.014        0.000                      0                  718        0.046        0.000                      0                  718        1.475        0.000                       0                   622  


--
Clock             WNS(ns)      TNS(ns)  TNS Failing Endpoints  TNS Total Endpoints      WHS(ns)      THS(ns)  THS Failing Endpoints  THS Total Endpoints     WPWS(ns)     TPWS(ns)  TPWS Failing Endpoints  TPWS Total Endpoints  
-----             -------      -------  ---------------------  -------------------      -------      -------  ---------------------  -------------------     --------     --------  ----------------------  --------------------  
## P=75
| CLB LUTs                | 4290 |     0 |          0 |    871680 |  0.49 |
| CLB Registers           | 1872 |     0 |          0 |   1743360 |  0.11 |
| CLB Registers                              | 1872 |     0 |          0 |   1743360 |  0.11 |
| CLB LUTs                   |    2 | 4288 |  <0.01 |   0.99 |
| Design Timing Summary
| ---------------------
------------------------------------------------------------------------------------------------

    WNS(ns)      TNS(ns)  TNS Failing Endpoints  TNS Total Endpoints      WHS(ns)      THS(ns)  THS Failing Endpoints  THS Total Endpoints     WPWS(ns)     TPWS(ns)  TPWS Failing Endpoints  TPWS Total Endpoints  
    -------      -------  ---------------------  -------------------      -------      -------  ---------------------  -------------------     --------     --------  ----------------------  --------------------  
      0.877        0.000                      0                 2168        0.046        0.000                      0                 2168        1.475        0.000                       0                  1872  


--
Clock             WNS(ns)      TNS(ns)  TNS Failing Endpoints  TNS Total Endpoints      WHS(ns)      THS(ns)  THS Failing Endpoints  THS Total Endpoints     WPWS(ns)     TPWS(ns)  TPWS Failing Endpoints  TPWS Total Endpoints  
-----             -------      -------  ---------------------  -------------------      -------      -------  ---------------------  -------------------     --------     --------  ----------------------  --------------------  
[cs2401.02@rce rtl]$ 