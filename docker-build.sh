#!/usr/bin/env bash
cd $( cd -- "$( dirname -- "${BASH_SOURCE[0]}" )" &> /dev/null && pwd )
sudo docker build -t driftdenialnx-build .
sudo docker run --rm --user "$(id -u):$(id -g)" -v "$PWD":/work driftdenialnx-build
