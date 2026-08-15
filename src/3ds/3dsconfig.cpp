
#include "3ds.h"
#include "string.h"
#include "3dsconfig.h"

static FILE    *fp = NULL;
static bool    WriteMode = false;
static char    fileBuffer[4096];

//----------------------------------------------------------------------
// Opens a config .cfg file.
//----------------------------------------------------------------------
bool config3dsOpenFile(const char *filename, bool fileWriteMode)
{
    if (!fp)
    {
        WriteMode = fileWriteMode;
        fileBuffer[0] = 0;
        if (fileWriteMode)
            fp = fopen(filename, "w+");
        else
            fp = fopen(filename, "r");
        if (fp)
            return true;
        else
            return false;
    }

    return false;
}


//----------------------------------------------------------------------
// Closes the config file.
//
// Contract: false means "buffered writes may have been lost". That can
// only happen in write mode, so a read always reports true - a spurious
// failure there would make the caller fall back to defaults and discard
// settings it had already read successfully.
//----------------------------------------------------------------------
bool config3dsCloseFile()
{
    if (!fp)
        return true;        // nothing open, nothing buffered, nothing lost

    bool ok = true;
    FILE *closing = fp;

    // Release the singleton before anything that can fail. Leaving fp set
    // on an error path would strand it: config3dsOpenFile refuses to open
    // while one is held, so every later config read and write would
    // silently become a no-op.
    fp = NULL;

    if (WriteMode)
    {
        if (strlen(fileBuffer) != 0)
        {
            // fputs, not fprintf: fileBuffer holds user data (the Dir= and
            // ROM= lines are SD-card paths), so passing it as a format
            // string lets a '%' in a filename be read as a conversion.
            if (fputs(fileBuffer, closing) == EOF)
                ok = false;
        }

        // fclose flushes. On a write handle a failure here means the tail
        // of the file never reached the card - that is a failed save, not
        // a cleanup detail, so it propagates.
        if (fclose(closing) != 0)
            ok = false;
    }
    else
    {
        // Read mode: nothing was buffered, so a close failure cannot have
        // lost data. Close it and report success either way.
        (void)fclose(closing);
    }

    fileBuffer[0] = 0;
    return ok;
}



//----------------------------------------------------------------------
// Load / Save an int32 value specific to game.
//----------------------------------------------------------------------
void config3dsReadWriteInt32(const char *format, int *value, int minValue, int maxValue)
{
    if (!fp)
        return;
    //if (strlen(format) == 0)
    //    return;

    if (WriteMode)
    {
        char tempBuffer[1024] = { 0 };
        if (value != NULL)
        {
            //printf ("Writing %s %d\n", format, *value);
        	//fprintf(fp, format, *value);
            snprintf(tempBuffer, sizeof(tempBuffer), format, *value);
        }
        else
        {
            //printf ("Writing %s\n", format);
        	//fprintf(fp, format);
            snprintf(tempBuffer, sizeof(tempBuffer), "%s", format);
        }

        // Flush the text buffer to disk
        //
        // >= sizeof(): at exactly 4096 the old test did not flush, and the
        // strcat below then wrote 4096 chars plus the terminator - one byte
        // past the end. fputs, not fprintf: fileBuffer holds user data.
        if (strlen(fileBuffer) + strlen(tempBuffer) >= sizeof(fileBuffer))
        {
            fputs(fileBuffer, fp);
            fileBuffer[0] = 0;
        }
        strcat(fileBuffer, tempBuffer);
    }
    else
    {
        if (value != NULL)
        {
            fscanf(fp, format, value);
            if (*value < minValue)
                *value = minValue;
            if (*value > maxValue)
                *value = maxValue;
            //printf ("Scanned %d\n", *value);
        }
        else
        {
            fscanf(fp, format);
            //printf ("skipped line\n");
        }
    }
}


//----------------------------------------------------------------------
// Load / Save a string specific to game.
//----------------------------------------------------------------------
void config3dsReadWriteString(const char *writeFormat, const char *readFormat, char *value)
{
    if (!fp)
        return;

    if (WriteMode)
    {
        char tempBuffer[1024] = { 0 };
        if (value != NULL)
        {
            //printf ("Writing %s %d\n", format, *value);
        	//fprintf(fp, writeFormat, value);
            snprintf(tempBuffer, sizeof(tempBuffer), writeFormat, value);

        }
        else
        {
            //printf ("Writing %s\n", format);
        	//fprintf(fp, writeFormat);
            snprintf(tempBuffer, sizeof(tempBuffer), "%s", writeFormat);
        }

        // Flush the text buffer to disk
        //
        // Same two fixes as config3dsReadWriteInt32: >= sizeof() so the
        // strcat below cannot write the terminator one byte past the end,
        // and fputs so a '%' in a ROM path is not read as a conversion.
        // This path is where those paths actually arrive - it is the one
        // that writes the Dir= and ROM= lines.
        if (strlen(fileBuffer) + strlen(tempBuffer) >= sizeof(fileBuffer))
        {
            fputs(fileBuffer, fp);
            fileBuffer[0] = 0;
        }
        strcat(fileBuffer, tempBuffer);

    }
    else
    {
        if (value != NULL)
        {
            fscanf(fp, readFormat, value);
            char c;
            fscanf(fp, "%c", &c);
            //printf ("Scanned %s\n", value);
        }
        else
        {
            fscanf(fp, readFormat);
            char c;
            fscanf(fp, "%c", &c);
            //fscanf(fp, "%s", dummyString);
            //printf ("skipped line\n");
        }
    }
}
