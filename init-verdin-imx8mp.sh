#!/bin/bash

# if direcotry linux does not exist
if [ ! -d "linux" ]; then
    git clone -b toradex_6.6-2.2.x-imx git://git.toradex.com/linux-toradex.git linux
fi
wget https://artifacts.toradex.com/artifactory/torizoncore-oe-prod-frankfurt/scarthgap-7.x.y/release/13/verdin-imx8mp/torizon/torizon-docker/oedeploy/torizon-docker-verdin-imx8mp-Tezi.tar
