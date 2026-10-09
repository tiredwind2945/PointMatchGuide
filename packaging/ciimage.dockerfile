FROM local/qt-builder:6.10.2-cpp17-ubuntu22.04
ENV QT_VERSION=6.10.2 \
    QT_ROOT=/opt/Qt/6.10.2/gcc_64 \
    LC_ALL=C.UTF-8
COPY cisetup.sh /tmp/pmg-cisetup.sh
RUN bash /tmp/pmg-cisetup.sh && rm /tmp/pmg-cisetup.sh
