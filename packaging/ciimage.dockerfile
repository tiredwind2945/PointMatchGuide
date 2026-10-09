FROM local/qt-builder:5.15.2-6.10.3-ubuntu20.04
ENV QT_VERSION=6.10.3 \
    QT_ROOT=/opt/Qt/6.10.3/gcc_64 \
    CC=gcc-10 \
    CXX=g++-10 \
    LC_ALL=C.UTF-8
ENV PATH="${QT_ROOT}/bin:${PATH}" \
    LD_LIBRARY_PATH="${QT_ROOT}/lib" \
    CMAKE_PREFIX_PATH="${QT_ROOT}"
COPY cisetup.sh /tmp/pmg-cisetup.sh
RUN bash /tmp/pmg-cisetup.sh && rm /tmp/pmg-cisetup.sh
ENTRYPOINT []
CMD ["bash"]
