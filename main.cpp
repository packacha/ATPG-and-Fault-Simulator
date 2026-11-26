#include "readckt.cpp"

int main()
{
   char cline[MAXLINE], wstr[MAXLINE];

   while (!Done)
   {
      printf("\nCommand>");
      if (!fgets(cline, sizeof(cline), stdin))
         break;

      int argument_offset;
      if (sscanf(cline, "%s%n", wstr, &argument_offset) != 1)
         continue;
      for (char *letter = wstr; *letter; ++letter)
         *letter = static_cast<char>(toupper(static_cast<unsigned char>(*letter)));

      int index = 0;
      while (index < NUMFUNCS && strcmp(wstr, command[index].name) != 0)
         ++index;
      if (index == NUMFUNCS)
      {
         printf("Unknown command: %s\n", wstr);
         continue;
      }

      // The command handlers read their arguments through the shared cursor.
      cp = cline + argument_offset;
      cp += strspn(cp, " \t");
      if (command[index].state <= Gstate)
         command[index].fptr();
      else
         printf("Execution out of sequence!\n");
   }
   return 0;
}
