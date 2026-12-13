#include "UaeListBox.hpp"
#ifdef USE_SDL2
#include <guisan/widgets/listbox.hpp>
#include <guisan/basiccontainer.hpp>
#include <guisan/font.hpp>
#include <guisan/graphics.hpp>
#include <guisan/listmodel.hpp>
#else
#include "guichan/widgets/listbox.hpp"
#include "guichan/basiccontainer.hpp"
#include "guichan/font.hpp"
#include "guichan/graphics.hpp"
#include "guichan/listmodel.hpp"
#endif


// The theme's color for the selected row of a list without the focus
extern gcn::Color gui_inactiveSelectionCol;

namespace gcn
{

    UaeListBox::UaeListBox()
      : ListBox()
    {
    }

    UaeListBox::UaeListBox(ListModel *listModel)
      : ListBox(listModel)
    {
    }

    UaeListBox::~UaeListBox()
    {
    }
    
    void UaeListBox::AddColumn(int position, ListModel* listModel)
    {
      subColumnPos.push_back(position);
      subColumnList.push_back(listModel);
    }
      
    void UaeListBox::draw(Graphics* graphics)
    {
        graphics->setColor(getBackgroundColor());
        graphics->fillRectangle(Rectangle(0, 0, getWidth(), getHeight()));

        if (mListModel == NULL)
        {
            return;
        }

        graphics->setColor(getForegroundColor());
        graphics->setFont(getFont());
         
        // Check the current clip area so we don't draw unnecessary items
        // that are not visible.
        const ClipRectangle currentClipArea = graphics->getCurrentClipArea();
#ifdef USE_SDL2
		    int rowHeight = getFont()->getHeight();
#else
        int rowHeight = getRowHeight();
#endif
        
		    // Calculate the number of rows to draw by checking the clip area.
		    // The addition of two makes covers a partial visible row at the top
		    // and a partial visible row at the bottom.
		    int numberOfRows = currentClipArea.height / rowHeight + 2;

        if (numberOfRows > mListModel->getNumberOfElements())
        {
            numberOfRows = mListModel->getNumberOfElements();
        }

    		// Calculate which row to start drawing. If the list box 
    		// has a negative y coordinate value we should check if
    		// we should drop rows in the begining of the list as
    		// they might not be visible. A negative y value is very
    		// common if the list box for instance resides in a scroll
    		// area and the user has scrolled the list box downwards.
    		int startRow;    	
    		if (getY() < 0)
    		{
    			startRow = -1 * (getY() / rowHeight);
    		}
    		else
    		{
    			startRow = 0;
    		}

    		int i;
    		// The y coordinate where we start to draw the text is
    		// simply the y coordinate multiplied with the font height.
    		int y = rowHeight * startRow;
        for (i = startRow; i < startRow + numberOfRows; ++i)
        {
          for (int col = 0; col < 1 + subColumnPos.size(); ++col)
          {
            int x = 0;
            if(col > 0)
              x = subColumnPos[col - 1];
              
            if (i == mSelected)
            {
                if(isFocused())
                  graphics->setColor(getSelectionColor());
                else
                  graphics->setColor(gui_inactiveSelectionCol);
                graphics->fillRectangle(Rectangle(x, y, getWidth(), rowHeight));
           } else if(col > 0) {
                graphics->setColor(getBackgroundColor());
                graphics->fillRectangle(Rectangle(x - 4, y, getWidth(), rowHeight));
            }            
            graphics->setColor(getForegroundColor());
			
      			// If the row height is greater than the font height we
      			// draw the text with a center vertical alignment.
      			std::string text;
      			if(col == 0)
      			  text = mListModel->getElementAt(i);
      			else
      			  text = subColumnList[col - 1]->getElementAt(i);
      			  
      			// A row that starts with UAELISTBOX_CLOSED or UAELISTBOX_OPEN is the
      			// title of a group: draw a triangle pointing right or down before it
      			int textX = 1 + x;
      			if (!text.empty() && (text[0] == UAELISTBOX_CLOSED || text[0] == UAELISTBOX_OPEN))
      			{
      			  int size = getFont()->getHeight() / 2;
      			  if (size < 5)
      			    size = 5;
      			  size |= 1;  // odd, so the tip is one pixel
      			  int half = size / 2;
      			  int tx = textX + 2;
      			  int ty = y + (rowHeight - size) / 2;
      			  if (text[0] == UAELISTBOX_CLOSED)
      			  {
      			    for (int d = 0; d <= half; ++d)  // columns from the base to the tip
      			      graphics->drawLine(tx + d, ty + d, tx + d, ty + size - 1 - d);
      			  }
      			  else
      			  {
      			    for (int d = 0; d <= half; ++d)  // rows from the base to the tip
      			      graphics->drawLine(tx + d, ty + half / 2 + d, tx + size - 1 - d, ty + half / 2 + d);
      			  }
      			  text.erase(0, 1);
      			  textX += size + 6;
      			}

      			if (rowHeight > getFont()->getHeight())
      			{
      				graphics->drawText(text, textX, y + rowHeight / 2 - getFont()->getHeight() / 2);
      			}
      			else
      			{
      				graphics->drawText(text, textX, y);
      			}
          }

          y += rowHeight;
        }
    }

}
