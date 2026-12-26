add_library(SharkWayfarer STATIC src/catalog.cpp src/entry_wire.cpp src/entry_client.cpp src/equipment.cpp)
target_include_directories(SharkWayfarer PUBLIC include)
target_link_libraries(SharkWayfarer PUBLIC EngineCore)
shark_configure_target(SharkWayfarer)
shark_classify_target(SharkWayfarer reference)

if(TARGET EngineStorage)
    add_library(SharkWayfarerServer STATIC server/src/entry_server.cpp server/src/inventory.cpp
        server/src/equipment_server.cpp server/src/quests.cpp server/src/trade.cpp
        server/src/party.cpp server/src/chat.cpp)
    target_include_directories(SharkWayfarerServer PUBLIC server/include)
    target_link_libraries(SharkWayfarerServer PUBLIC SharkWayfarer EngineStorage)
    shark_configure_target(SharkWayfarerServer)
    shark_classify_target(SharkWayfarerServer reference_server)
endif()
