set(SHMRING_DEMO_NAME "shmring_demo" CACHE STRING "Shared memory segment name for examples")
set(SHMRING_CAPACITY 65536 CACHE STRING "Ring buffer capacity (power of two)")

function(configure_shmring_example target_name source_file)
    add_executable(${target_name} ${source_file})
    target_link_libraries(${target_name} PRIVATE shmring::core)
    target_compile_definitions(${target_name} PRIVATE
        SHMRING_DEMO_NAME="${SHMRING_DEMO_NAME}"
        SHMRING_CAPACITY=${SHMRING_CAPACITY})
endfunction()

configure_shmring_example(shmring_producer producer/main.cpp)
configure_shmring_example(shmring_consumer consumer/main.cpp)