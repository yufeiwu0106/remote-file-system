#!/bin/bash

# Test script - Remote File System

echo "========================================="
echo "Remote File System Test Script"
echo "========================================="
echo ""

# Color definitions
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
NC='\033[0m' # No Color

# Check if server is running
check_server() {
    if pgrep -x "rfserver" > /dev/null; then
        echo -e "${GREEN}✓ Server is running${NC}"
        return 0
    else
        echo -e "${RED}✗ Server is not running${NC}"
        return 1
    fi
}

# Test function
run_test() {
    local test_name=$1
    shift
    local cmd=$@
    
    echo -e "\n${YELLOW}Test: ${test_name}${NC}"
    echo "Command: $cmd"
    
    if $cmd; then
        echo -e "${GREEN}✓ PASS${NC}"
        return 0
    else
        echo -e "${RED}✗ FAIL${NC}"
        return 1
    fi
}

# Cleanup function
cleanup() {
    echo -e "\n${YELLOW}Cleaning up...${NC}"
    rm -rf test_data storage
    killall rfserver 2>/dev/null
}

# Main test flow
main() {
    # 1. Compile
    echo -e "${YELLOW}Step 1: Building...${NC}"
    make clean
    if ! make; then
        echo -e "${RED}Build failed!${NC}"
        exit 1
    fi
    echo -e "${GREEN}✓ Build successful${NC}"
    
    # 2. Setup
    echo -e "\n${YELLOW}Step 2: Setting up...${NC}"
    make setup
    mkdir -p test_data
    
    # 3. Start server
    echo -e "\n${YELLOW}Step 3: Starting server...${NC}"
    ./rfserver &
    SERVER_PID=$!
    sleep 1
    
    if ! check_server; then
        echo -e "${RED}Failed to start server${NC}"
        exit 1
    fi
    
    # 4. Create test files
    echo -e "\n${YELLOW}Step 4: Creating test files...${NC}"
    echo "This is test file 1" > test_data/test1.txt
    echo "This is test file 2 - version 1" > test_data/test2.txt
    dd if=/dev/zero of=test_data/large.bin bs=1M count=5 2>/dev/null
    echo -e "${GREEN}✓ Test files created${NC}"
    
    # 5. Test WRITE
    echo -e "\n${YELLOW}Step 5: Testing WRITE command...${NC}"
    run_test "Write test1.txt" ./rfs WRITE test_data/test1.txt remote/test1.txt
    run_test "Write test2.txt" ./rfs WRITE test_data/test2.txt remote/folder/test2.txt
    run_test "Write large file" ./rfs WRITE test_data/large.bin remote/large.bin
    
    # 6. Test versioning
    echo -e "\n${YELLOW}Step 6: Testing versioning...${NC}"
    echo "This is test file 2 - version 2" > test_data/test2.txt
    run_test "Write version 2" ./rfs WRITE test_data/test2.txt remote/folder/test2.txt
    echo "This is test file 2 - version 3" > test_data/test2.txt
    run_test "Write version 3" ./rfs WRITE test_data/test2.txt remote/folder/test2.txt
    
    # 7. Test LS
    echo -e "\n${YELLOW}Step 7: Testing LS command...${NC}"
    run_test "List versions" ./rfs LS remote/folder/test2.txt
    
    # 8. Test GET
    echo -e "\n${YELLOW}Step 8: Testing GET command...${NC}"
    run_test "Get current version" ./rfs GET remote/test1.txt test_data/downloaded1.txt
    run_test "Get with auto naming" ./rfs GET remote/folder/test2.txt
    run_test "Get specific version" ./rfs GET remote/folder/test2.txt:v2 test_data/version2.txt
    run_test "Get large file" ./rfs GET remote/large.bin test_data/large_downloaded.bin
    
    # 9. Verify file contents
    echo -e "\n${YELLOW}Step 9: Verifying file contents...${NC}"
    if diff test_data/test1.txt test_data/downloaded1.txt > /dev/null; then
        echo -e "${GREEN}✓ File content matches${NC}"
    else
        echo -e "${RED}✗ File content mismatch${NC}"
    fi
    
    if diff test_data/large.bin test_data/large_downloaded.bin > /dev/null; then
        echo -e "${GREEN}✓ Large file content matches${NC}"
    else
        echo -e "${RED}✗ Large file content mismatch${NC}"
    fi
    
    # 10. Test RM
    echo -e "\n${YELLOW}Step 10: Testing RM command...${NC}"
    run_test "Delete file" ./rfs RM remote/test1.txt
    
    # 11. Test concurrent access (using bash background processes)
    echo -e "\n${YELLOW}Step 11: Testing concurrent access...${NC}"
    echo "Creating 10 concurrent write operations..."
    for i in $(seq 1 10); do
        echo "Concurrent test $i" > test_data/concurrent$i.txt
        ./rfs WRITE test_data/concurrent$i.txt remote/concurrent$i.txt &
    done
    wait  # Wait for all background processes to complete
    
    # Verify concurrent writes
    CONCURRENT_COUNT=$(find storage/remote -name "concurrent*.txt" 2>/dev/null | wc -l | tr -d ' ')
    if [ "$CONCURRENT_COUNT" -eq 10 ]; then
        echo -e "${GREEN}✓ Concurrent operations completed ($CONCURRENT_COUNT/10 files)${NC}"
    else
        echo -e "${RED}✗ Concurrent operations failed ($CONCURRENT_COUNT/10 files)${NC}"
    fi
    
    # 12. Display storage structure
    echo -e "\n${YELLOW}Step 12: Storage structure:${NC}"
    tree storage/ 2>/dev/null || find storage/ -print
    
    # 13. Statistics
    echo -e "\n${YELLOW}=== Test Summary ===${NC}"
    echo "Storage used: $(du -sh storage/ 2>/dev/null | cut -f1)"
    echo "Files in storage: $(find storage/ -type f 2>/dev/null | wc -l)"
    echo "Versions created: $(find storage/.versions/ -type f 2>/dev/null | wc -l)"
    
    # 14. Stop server
    echo -e "\n${YELLOW}Step 13: Stopping server...${NC}"
    ./rfs STOP
    sleep 1
    
    if pgrep -x "rfserver" > /dev/null; then
        kill $SERVER_PID
        echo -e "${YELLOW}Server stopped forcefully${NC}"
    else
        echo -e "${GREEN}✓ Server stopped gracefully${NC}"
    fi
    
    echo -e "\n${GREEN}=========================================${NC}"
    echo -e "${GREEN}All tests completed!${NC}"
    echo -e "${GREEN}=========================================${NC}"
}

# Handle CTRL-C
trap cleanup EXIT

# Run tests
main