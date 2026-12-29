typedef struct read_entire_file_result {
    String content;
    Platform_File_Read_Status status;
    int error_number;
    bool error;
} Read_Entire_File_Result;

Read_Entire_File_Result read_file_with_options(String filename, Allocator allocator, bool reject_binary) {
    char *cstring                    = to_cstring_with_allocator(filename, temporary_allocator);
    String content                   = { 0 };
    int error_number                 = 0;
    Platform_File_Read_Status status = platform_read_text_file(cstring, allocator, reject_binary, &content, &error_number);

    return (Read_Entire_File_Result) {
        .content      = content,
        .status       = status,
        .error_number = error_number,
        .error        = (status != PLATFORM_FILE_READ_OK),
    };
}

Read_Entire_File_Result read_text_file_with_allocator(String filename, Allocator allocator) {
    return read_file_with_options(filename, allocator, true);
}

Read_Entire_File_Result read_text_file(String filename) {
    return read_text_file_with_allocator(filename, default_allocator);
}
