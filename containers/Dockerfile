FROM gcc:16.2.0-trixie
RUN apt-get update \
    && apt-get install -y --no-install-recommends python3 python3-venv ninja-build \
    && rm -rf /var/lib/apt/lists/* \
    && python3 -m venv /opt/cppe-tools \
    && /opt/cppe-tools/bin/pip install --no-cache-dir cmake==4.4.1
ENV PATH="/opt/cppe-tools/bin:${PATH}"
WORKDIR /workspace
CMD ["bash"]
