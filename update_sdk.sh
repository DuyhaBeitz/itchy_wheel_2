cd /code/lil_engine/
./rebuild.sh
#./web_build.sh
#./build_android.sh
./linux_package_sdk_basic_backend.sh
cd /code/itchy_wheel_2/
rm -rf /code/itchy_wheel_2/lil_engine_sdk
cp -r /code/lil_engine/lil_engine_sdk /code/itchy_wheel_2/
