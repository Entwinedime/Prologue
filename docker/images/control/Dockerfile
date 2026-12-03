ARG BASE_IMAGE=prologue-sglang:ubuntu22.04
FROM ${BASE_IMAGE}

ENV LD_PRELOAD=""

# Native control uses CPU metadata; accelerator discovery and observation plugins are not part of prediction.
RUN python3 -m pip uninstall -y torch-npu flash-attn-npu prologue-collection

WORKDIR /opt/prologue/control
COPY src/python/prologue/__init__.py ./prologue/
COPY src/python/prologue/integrations/__init__.py ./prologue/integrations/
COPY src/python/prologue/integrations/frameworks/__init__.py ./prologue/integrations/frameworks/
COPY src/python/prologue/integrations/frameworks/sglang/__init__.py ./prologue/integrations/frameworks/sglang/
COPY src/python/prologue/integrations/platforms/__init__.py ./prologue/integrations/platforms/
COPY src/python/prologue/integrations/platforms/ascend/__init__.py src/python/prologue/integrations/platforms/ascend/spec.py ./prologue/integrations/platforms/ascend/
COPY src/python/prologue/integrations/runtimes/__init__.py ./prologue/integrations/runtimes/
COPY src/python/prologue/integrations/runtimes/pytorch/__init__.py src/python/prologue/integrations/runtimes/pytorch/shared.py src/python/prologue/integrations/runtimes/pytorch/control.py ./prologue/integrations/runtimes/pytorch/
COPY src/python/prologue/workers/__init__.py ./prologue/workers/
COPY src/python/prologue/workers/control.py ./prologue/workers/
COPY src/python/prologue/common/__init__.py src/python/prologue/common/workload.py ./prologue/common/
COPY src/python/prologue/integrations/frameworks/sglang/abi ./prologue/integrations/frameworks/sglang/abi/
COPY src/python/prologue/integrations/frameworks/sglang/shared/__init__.py src/python/prologue/integrations/frameworks/sglang/shared/configuration.py src/python/prologue/integrations/frameworks/sglang/shared/layouts.py src/python/prologue/integrations/frameworks/sglang/shared/batches.py src/python/prologue/integrations/frameworks/sglang/shared/calls.py src/python/prologue/integrations/frameworks/sglang/shared/transport.py src/python/prologue/integrations/frameworks/sglang/shared/resources.py src/python/prologue/integrations/frameworks/sglang/shared/selection.py src/python/prologue/integrations/frameworks/sglang/shared/disaggregated_calls.py ./prologue/integrations/frameworks/sglang/shared/
COPY src/python/prologue/integrations/frameworks/sglang/control ./prologue/integrations/frameworks/sglang/control/
ENV PYTHONPATH=/opt/prologue/control
ENV SGLANG_USE_CPU_ENGINE=1
ENV OMP_NUM_THREADS=1

ENTRYPOINT ["python3", "-m", "prologue.workers.control"]
