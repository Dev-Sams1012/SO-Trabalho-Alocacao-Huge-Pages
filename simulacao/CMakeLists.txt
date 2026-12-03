add_library(simulacao STATIC src/executor_comandos.c)
target_include_directories(simulacao PUBLIC include)
target_link_libraries(simulacao PUBLIC core io)
