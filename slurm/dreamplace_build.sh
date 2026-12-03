#!/bin/bash
# Build DREAMPlaceFPGA (CPU-only; with tools/dreamplace/placedb_proxy_types.patch applied to the source) into ~/tools/DREAMPlaceFPGA with a private conda env (~/tools/dpf_env) and a
# capnproto 1.0.2 built with _GLIBCXX_USE_CXX11_ABI=0 (to match the pip torch 1.8.1 wheels) in ~/tools/dpf_deps.
# Usage: sbatch slurm/dreamplace_build.sh      (needs internet on the compute node: conda/pip + one wget in cmake)
#SBATCH -J dreamplace_build
#SBATCH --cpus-per-task=16
#SBATCH --mem=32G
#SBATCH --time=03:00:00
#SBATCH --exclude=node08
#SBATCH --output=logs/%x-%j.out
set -eo pipefail
T=$HOME/tools; DP=$T/DREAMPlaceFPGA; ENV=$T/dpf_env; DEPS=$T/dpf_deps
free_gb() { (quota -w 2>/dev/null || true) | awk 'NR==3{print int((102400*1024-$2)/1048576)}'; }
check() { f=$(free_gb); echo "[quota] free ~${f} GB"; [ "${f:-99}" -ge 12 ] || { echo "QUOTA LOW, abort"; exit 3; }; }
check
# 1. python env
if [ ! -x $ENV/bin/python ]; then
  $HOME/miniconda3/bin/conda create -y -p $ENV --override-channels -c conda-forge python=3.7 boost-cpp=1.74 cmake zlib bison flex make
fi
PY=$ENV/bin/python
$PY -c "import torch" 2>/dev/null || $PY -m pip install --no-cache-dir torch==1.8.1+cpu -f https://download.pytorch.org/whl/torch_stable.html
$PY -m pip install --no-cache-dir "numpy<1.22" "scipy<1.8" "matplotlib<3.6" pyunpack patool pkgconfig "igraph<0.11" "cython<3" cairocffi
check
# 2. capnproto with the old C++ ABI
if [ ! -x $DEPS/bin/capnp ]; then
  B=/tmp/capnp_$SLURM_JOB_ID; mkdir -p $B; tar xzf $T/dl/capnproto-c++-1.0.2.tar.gz -C $B
  cd $B/capnproto-c++-1.0.2
  CXXFLAGS="-O2 -fPIC -D_GLIBCXX_USE_CXX11_ABI=0" ./configure --prefix=$DEPS --disable-shared >/dev/null
  make -j16 >/dev/null && make install >/dev/null; cd /; rm -rf $B
fi
export PATH=$DEPS/bin:$ENV/bin:$PATH
# pycapnp against our capnp (python side: IFWriter reads the device / writes *.phys)
$PY -c "import capnp" 2>/dev/null || CFLAGS="-I$DEPS/include" LDFLAGS="-L$DEPS/lib" CXXFLAGS="-D_GLIBCXX_USE_CXX11_ABI=0" \
  $PY -m pip install --no-cache-dir --no-binary pycapnp "pycapnp==1.3.0" --install-option="--force-system-libcapnp" \
  || $PY -m pip install --no-cache-dir "pycapnp==1.3.0"
$PY -c "import capnp, torch; print('pycapnp', capnp.__version__ if hasattr(capnp,'__version__') else '?', 'torch', torch.__version__)"
# 3. DREAMPlaceFPGA (Limbo/lemon need cmake < 4: conda-forge gives 4.x and compute nodes have no system cmake)
CMK=$DEPS/cmake327/cmake/data/bin/cmake
[ -x $CMK ] || $PY -m pip install --no-cache-dir --target $DEPS/cmake327 "cmake==3.27.9"
cd $DP; rm -rf $DP/build; mkdir $DP/build; cd $DP/build
$CMK .. -DCMAKE_INSTALL_PREFIX=$DP -DPYTHON_EXECUTABLE=$PY -DCMAKE_PREFIX_PATH="$DEPS;$ENV" \
  -DBOOST_ROOT=$ENV -DCMAKE_CXX_ABI=0 -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_SHARED_LINKER_FLAGS="-L$DEPS/lib" -DCMAKE_MODULE_LINKER_FLAGS="-L$DEPS/lib" > $T/dpf_work/cmake.log 2>&1
make -j16 > $T/dpf_work/make.log 2>&1 || { grep -E "error:|cannot find" $T/dpf_work/make.log | head; exit 1; }
make install > $T/dpf_work/install.log 2>&1
check
du -sh $DP $ENV $DEPS
echo DPF_BUILD_DONE
